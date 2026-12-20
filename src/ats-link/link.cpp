#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>
#include "ats_config.h"
#include "ats_link.h"

namespace ats {
namespace {
const uint8_t *peerMac = nullptr;
QueueHandle_t rxQueue = nullptr;
bool wifiStarted = false;
bool nowStarted = false;

void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
  // Arduino-ESP32 2.x / ESP-IDF 4.4 callback signature. Never drive GPIO here.
  if (!peerMac || !rxQueue || !mac || !data || len != static_cast<int>(sizeof(Packet)) ||
      memcmp(mac, peerMac, 6) != 0) return;
  Packet packet;
  memcpy(&packet, data, sizeof(packet));
  if (valid(packet)) xQueueSend(rxQueue, &packet, 0);
}
}

bool begin(Role role) {
  if (!ats_config::configured) return false;
  const uint8_t *selfMac = role == Role::Station ? ats_config::stationMac : ats_config::receiverMac;
  peerMac = role == Role::Station ? ats_config::receiverMac : ats_config::stationMac;
  if (!rxQueue) rxQueue = xQueueCreate(8, sizeof(Packet));
  if (!rxQueue) return false;

  WiFi.persistent(false);
  wifiStarted = true;
  if (!WiFi.mode(WIFI_STA)) { end(); return false; }
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false); // no association with an access point
  uint8_t actualMac[6];
  if (esp_wifi_get_mac(WIFI_IF_STA, actualMac) != ESP_OK ||
      memcmp(actualMac, selfMac, sizeof(actualMac)) != 0 ||
      esp_wifi_set_channel(ats_config::channel, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
      esp_wifi_set_ps(WIFI_PS_NONE) != ESP_OK ||
      esp_now_init() != ESP_OK) {
    end();
    return false;
  }
  nowStarted = true;
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, peerMac, 6);
  memcpy(peer.lmk, ats_config::lmk, sizeof(peer.lmk));
  peer.channel = ats_config::channel;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = true;
  if (esp_now_set_pmk(ats_config::pmk) != ESP_OK ||
      esp_now_add_peer(&peer) != ESP_OK ||
      esp_now_register_recv_cb(onReceive) != ESP_OK) {
    end();
    return false;
  }
  return true;
}

bool send(const Packet &packet) {
  return nowStarted && valid(packet) &&
      esp_now_send(peerMac, reinterpret_cast<const uint8_t *>(&packet), sizeof(packet)) == ESP_OK;
}
bool receive(Packet &packet) {
  return rxQueue && xQueueReceive(rxQueue, &packet, 0) == pdTRUE;
}
void end() {
  if (nowStarted) {
    esp_now_unregister_recv_cb();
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
