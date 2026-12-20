#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>
#include "ats_config.h"
#include "ats_link.h"
#include "ats_debug.h"

namespace ats {
namespace {
const uint8_t *peerMac = nullptr;
QueueHandle_t rxQueue = nullptr;
bool wifiStarted = false;
bool nowStarted = false;
#ifdef ATS_AIR_DEBUG
struct AirLog {
  uint8_t destination[6];
  int8_t rssi;
  uint8_t channel;
  uint8_t frameControl;
  uint16_t length;
};
QueueHandle_t airQueue = nullptr;
bool airStarted = false;
void onAirFrame(void *buffer, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT || !buffer || !peerMac || !airQueue) return;
  const auto *frame = static_cast<const wifi_promiscuous_pkt_t *>(buffer);
  if (frame->rx_ctrl.sig_len < 24) return;
  // Only inspect the public 802.11 header of frames from our configured peer.
  // Never copy/decode/log the encrypted payload or other devices' traffic.
  if (memcmp(frame->payload + 10, peerMac, 6) != 0) return;
  AirLog entry{};
  memcpy(entry.destination, frame->payload + 4, 6);
  entry.rssi = frame->rx_ctrl.rssi;
  entry.channel = frame->rx_ctrl.channel;
  entry.frameControl = frame->payload[0];
  entry.length = frame->rx_ctrl.sig_len;
  xQueueSend(airQueue, &entry, 0);
}
#endif
#ifdef ATS_DEBUG
struct RxLog { uint8_t mac[6]; int len; const char *reason; bool transmit; };
QueueHandle_t logQueue = nullptr;
void logChannel() {
  uint8_t primary = 0;
  wifi_second_chan_t secondary = WIFI_SECOND_CHAN_NONE;
  const esp_err_t status = esp_wifi_get_channel(&primary, &secondary);
  int8_t power = 0;
  const esp_err_t powerStatus = esp_wifi_get_max_tx_power(&power);
  ATS_LOG("radio actual_channel=%u configured_channel=%u get_channel_status=%d max_tx_power_quarter_dbm=%d power_status=%d",
      primary, ats_config::channel, static_cast<int>(status), static_cast<int>(power), static_cast<int>(powerStatus));
}
void logReceive(const uint8_t *mac, int len, const char *reason) {
  if (!logQueue) return;
  RxLog entry{};
  if (mac) memcpy(entry.mac, mac, 6);
  entry.len = len;
  entry.reason = reason;
  xQueueSend(logQueue, &entry, 0); // Never print/block in the Wi-Fi callback.
}
void onSend(const uint8_t *mac, esp_now_send_status_t status) {
  if (!logQueue) return;
  RxLog entry{};
  if (mac) memcpy(entry.mac, mac, 6);
  entry.transmit = true;
  entry.reason = status == ESP_NOW_SEND_SUCCESS ? "MAC delivery SUCCESS" : "MAC delivery FAIL";
  xQueueSend(logQueue, &entry, 0);
}
#else
void logReceive(const uint8_t *, int, const char *) {}
#endif

void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
  // Arduino-ESP32 2.x / ESP-IDF 4.4 callback signature. Never drive GPIO here.
  if (!peerMac || !rxQueue || !mac || !data) {
    logReceive(mac, len, "not ready/null data"); return;
  }
  if (memcmp(mac, peerMac, 6) != 0) {
    logReceive(mac, len, "unexpected sender"); return;
  }
  if (len != static_cast<int>(sizeof(Packet))) {
    logReceive(mac, len, "wrong length"); return;
  }
  Packet packet;
  memcpy(&packet, data, sizeof(packet));
  if (!valid(packet)) { logReceive(mac, len, "invalid packet"); return; }
  logReceive(mac, len, xQueueSend(rxQueue, &packet, 0) == pdTRUE
      ? "queued" : "RX queue full");
}
}

bool begin(Role role) {
#ifdef ATS_DEBUG
  if (!logQueue) logQueue = xQueueCreate(16, sizeof(RxLog));
  if (!logQueue) { ATS_LOG("error: diagnostic queue allocation failed"); return false; }
#endif
  if (!ats_config::configured) { ATS_LOG("error: pairing not configured"); return false; }
  const uint8_t *selfMac = role == Role::Station ? ats_config::stationMac : ats_config::receiverMac;
  peerMac = role == Role::Station ? ats_config::receiverMac : ats_config::stationMac;
  if (!rxQueue) rxQueue = xQueueCreate(8, sizeof(Packet));
  if (!rxQueue) { ATS_LOG("error: RX queue allocation failed"); return false; }

  WiFi.persistent(false);
  wifiStarted = true;
  if (!WiFi.mode(WIFI_STA)) { ATS_LOG("error: Wi-Fi STA start failed"); end(); return false; }
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false); // no association with an access point
  uint8_t actualMac[6]{};
  if (esp_wifi_get_mac(WIFI_IF_STA, actualMac) != ESP_OK) {
    ATS_LOG("error: cannot read STA MAC"); end(); return false;
  }
  ATS_LOG("self=%02X:%02X:%02X:%02X:%02X:%02X expected=%02X:%02X:%02X:%02X:%02X:%02X",
      actualMac[0], actualMac[1], actualMac[2], actualMac[3], actualMac[4], actualMac[5],
      selfMac[0], selfMac[1], selfMac[2], selfMac[3], selfMac[4], selfMac[5]);
  if (memcmp(actualMac, selfMac, sizeof(actualMac)) != 0) {
    ATS_LOG("error: configured self MAC mismatch"); end(); return false;
  }
  if (esp_wifi_set_channel(ats_config::channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    ATS_LOG("error: channel setup failed"); end(); return false;
  }
  if (esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK) {
    ATS_LOG("error: Wi-Fi power-save setup failed"); end(); return false;
  }
  if (role == Role::Station) {
    constexpr int8_t requestedPower = ats_config::stationTxPowerDbm * 4;
    int8_t actualPower = 0;
    if (esp_wifi_set_max_tx_power(requestedPower) != ESP_OK ||
        esp_wifi_get_max_tx_power(&actualPower) != ESP_OK || actualPower != requestedPower) {
      ATS_LOG("error: station TX power limit setup/readback failed"); end(); return false;
    }
    ATS_LOG("station TX power verified=%d dBm", ats_config::stationTxPowerDbm);
  }
  if (esp_now_init() != ESP_OK) {
    ATS_LOG("error: ESP-NOW init failed"); end(); return false;
  }
  nowStarted = true;
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, peerMac, 6);
  memcpy(peer.lmk, ats_config::lmk, sizeof(peer.lmk));
#ifdef ATS_DEBUG_PROBE
  peer.channel = 0; // Follow explicitly selected local channel during bench tests.
#else
  peer.channel = ats_config::channel;
#endif
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = true;
  if (esp_now_set_pmk(ats_config::pmk) != ESP_OK ||
      esp_now_add_peer(&peer) != ESP_OK ||
      esp_now_register_recv_cb(onReceive) != ESP_OK) {
    ATS_LOG("error: ESP-NOW key/peer/callback setup failed");
    end();
    return false;
  }
#ifdef ATS_DEBUG
  esp_now_peer_info_t registeredPeer{};
  const esp_err_t peerStatus = esp_now_get_peer(peerMac, &registeredPeer);
  ATS_LOG("peer readback status=%d encrypted=%u LMK_match=%u channel=%u interface=%u MAC_match=%u",
      static_cast<int>(peerStatus), registeredPeer.encrypt,
      peerStatus == ESP_OK && memcmp(registeredPeer.lmk, ats_config::lmk, 16) == 0,
      registeredPeer.channel, static_cast<unsigned>(registeredPeer.ifidx),
      peerStatus == ESP_OK && memcmp(registeredPeer.peer_addr, peerMac, 6) == 0);
  if (esp_now_register_send_cb(onSend) != ESP_OK) {
    ATS_LOG("error: send diagnostic callback setup failed"); end(); return false;
  }
#endif
#ifdef ATS_AIR_DEBUG
  if (!airQueue) airQueue = xQueueCreate(16, sizeof(AirLog));
  wifi_promiscuous_filter_t filter{};
  filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
  if (airQueue && esp_wifi_set_promiscuous_filter(&filter) == ESP_OK &&
      esp_wifi_set_promiscuous_rx_cb(onAirFrame) == ESP_OK &&
      esp_wifi_set_promiscuous(true) == ESP_OK) {
    airStarted = true;
    ATS_LOG("peer radio metadata enabled (header/RSSI only)");
  } else {
    ATS_LOG("warning: peer radio metadata unavailable; ESP-NOW continues");
  }
#endif
  ATS_LOG("ESP-NOW ready channel=%u peer=%02X:%02X:%02X:%02X:%02X:%02X",
      ats_config::channel, peerMac[0], peerMac[1], peerMac[2], peerMac[3], peerMac[4], peerMac[5]);
  return true;
}

#ifdef ATS_DEBUG_PROBE
bool debugSetPower(uint8_t dbm) {
  if (!nowStarted || dbm < 2 || dbm > 20) return false;
  const esp_err_t status = esp_wifi_set_max_tx_power(static_cast<int8_t>(dbm * 4));
  ATS_LOG("debug power requested=%u dBm status=%d", dbm, static_cast<int>(status));
  logChannel();
  return status == ESP_OK;
}

bool debugSetChannel(uint8_t channel) {
  if (!nowStarted || channel < 1 || channel > 13) return false;
  const esp_err_t status = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  logChannel();
  ATS_LOG("debug channel change requested=%u status=%d", channel, static_cast<int>(status));
  return status == ESP_OK;
}
#endif

bool send(const Packet &packet) {
  if (!nowStarted || !valid(packet)) return false;
  const esp_err_t status = esp_now_send(peerMac, reinterpret_cast<const uint8_t *>(&packet), sizeof(packet));
#ifdef ATS_DEBUG
  logChannel();
#endif
  ATS_LOG("TX API status=%d kind=%u", static_cast<int>(status), static_cast<unsigned>(packet.kind));
  return status == ESP_OK;
}
bool receive(Packet &packet) {
#ifdef ATS_AIR_DEBUG
  AirLog air;
  for (unsigned i = 0; i < 2 && airQueue && xQueueReceive(airQueue, &air, 0) == pdTRUE; ++i) {
    ATS_LOG("AIR peer header destination=%02X:%02X:%02X:%02X:%02X:%02X channel=%u RSSI=%d dBm fc=0x%02X bytes=%u",
        air.destination[0], air.destination[1], air.destination[2], air.destination[3], air.destination[4], air.destination[5],
        air.channel, air.rssi, air.frameControl, air.length);
  }
#endif
#ifdef ATS_DEBUG
  static uint32_t lastRadioStatus = 0;
  if (static_cast<uint32_t>(millis() - lastRadioStatus) >= 5000) {
    lastRadioStatus = millis();
    logChannel();
  }
  RxLog entry;
  // Bound diagnostics work so traffic cannot delay the relay deadline indefinitely.
  for (unsigned i = 0; i < 4 && logQueue && xQueueReceive(logQueue, &entry, 0) == pdTRUE; ++i) {
    ATS_LOG("%s peer=%02X:%02X:%02X:%02X:%02X:%02X bytes=%d %s",
        entry.transmit ? "TX" : "RX", entry.mac[0], entry.mac[1], entry.mac[2], entry.mac[3], entry.mac[4], entry.mac[5],
        entry.len, entry.reason);
  }
#endif
  return rxQueue && xQueueReceive(rxQueue, &packet, 0) == pdTRUE;
}
void end() {
#ifdef ATS_AIR_DEBUG
  if (airStarted) {
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    airStarted = false;
  }
#endif
  if (nowStarted) {
    esp_now_unregister_recv_cb();
#ifdef ATS_DEBUG
    esp_now_unregister_send_cb();
#endif
    esp_now_deinit();
    nowStarted = false;
  }
  if (wifiStarted) {
    WiFi.mode(WIFI_OFF);
    wifiStarted = false;
  }
  // The queue lives until deep sleep, so a late Wi-Fi callback cannot access freed memory.
}
}
