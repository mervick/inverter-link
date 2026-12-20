#include <Arduino.h>
#include <Preferences.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include "ats_config.h"
#include "ats_link.h"
#include "ats_debug.h"
#ifdef ATS_DEBUG
#include <WiFi.h>
#endif

namespace {
Preferences prefs;
uint64_t lastEvent = 0;
uint64_t currentEvent = 0;
ats::Result result = ats::Result::None;
uint32_t acceptedAt = 0;
bool relayActive = false;

#ifdef ATS_DEBUG
void scanWifi() {
  ATS_LOG("Wi-Fi scan starting; ESP-NOW is not listening yet; start station only after ESP-NOW ready");
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_STA)) {
    ATS_LOG("Wi-Fi scan error: STA start failed; continuing with ESP-NOW setup");
    return;
  }
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  // One synchronous scan at boot, including hidden APs. Never scan during
  // ESP-NOW reception or an active relay window: scanning changes channels.
  const int16_t count = WiFi.scanNetworks(false, true);
  if (count < 0) {
    ATS_LOG("Wi-Fi scan failed status=%d; continuing with ESP-NOW setup", count);
  } else {
    ATS_LOG("Wi-Fi scan found %d access points (2.4 GHz)", count);
    // The scan result accessors use an 8-bit index in this Arduino core.
    for (int i = 0; i < count && i < 256; ++i) {
      String ssid = WiFi.SSID(i);
      // Keep nearby AP names from injecting control sequences into USB logs.
      for (unsigned j = 0; j < ssid.length(); ++j) {
        const uint8_t c = static_cast<uint8_t>(ssid[j]);
        if (c < 32 || c == 127 || c == '"') ssid[j] = '?';
      }
      ATS_LOG("Wi-Fi SSID=\"%s\" BSSID=%s channel=%ld RSSI=%ld dBm",
          ssid.length() ? ssid.c_str() : "<hidden>", WiFi.BSSIDstr(i).c_str(),
          static_cast<long>(WiFi.channel(i)), static_cast<long>(WiFi.RSSI(i)));
    }
    if (count > 256) ATS_LOG("Wi-Fi scan output limited to first 256 access points");
  }
  WiFi.scanDelete();
  ATS_LOG("Wi-Fi scan finished; configuring ESP-NOW on channel=%u", ats_config::channel);
}
#endif

void releaseRelay() {
  // Preload the configured OFF level before enabling the output driver.
  digitalWrite(ats_config::relayPin, ats_config::relayOffLevel);
  pinMode(ats_config::relayPin, OUTPUT);
  digitalWrite(ats_config::relayPin, ats_config::relayOffLevel);
  relayActive = false;
}
void activateRelay() {
  digitalWrite(ats_config::relayPin, ats_config::relayOnLevel);
  pinMode(ats_config::relayPin, OUTPUT);
  digitalWrite(ats_config::relayPin, ats_config::relayOnLevel);
  relayActive = true;
}
void sleepNow() {
  releaseRelay();
  ats::end(); // ESP-NOW and Wi-Fi off; Bluetooth was never started
  prefs.end();
  if (gpio_hold_en(static_cast<gpio_num_t>(ats_config::relayPin)) != ESP_OK) {
    ATS_LOG("error: relay OFF hold failed; staying awake with OFF level=%u", ats_config::relayOffLevel);
    return;
  }
  gpio_deep_sleep_hold_en();
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  ATS_LOG("entering deep sleep; reset/power cycle required to listen again");
#ifdef ATS_DEBUG
  Serial.flush();
#endif
  esp_deep_sleep_start();
}
void handleRequest(const ats::Packet &p) {
  ATS_LOG("packet kind=%u event=%016llX", static_cast<unsigned>(p.kind),
      static_cast<unsigned long long>(p.event));
  if (p.kind != ats::Kind::Activate) { ATS_LOG("ignored: expected ACTIVATE"); return; }
  if (currentEvent) {
    if (p.event == currentEvent) {
      const bool queued = ats::send(ats::ack(currentEvent, result));
      ATS_LOG("repeat: ACK enqueue=%s; pulse not extended", queued ? "OK" : "FAILED");
      (void)queued;
    } else { ATS_LOG("ignored: another event already active"); }
    return; // never extend the pulse or accept another event during this power cycle
  }

  if (p.event == lastEvent && ats_config::relayEnabled) {
    // Last request was recorded before actuation; don't repeat it after a brownout.
    result = ats::Result::Duplicate;
  } else if (!ats_config::relayEnabled) {
    result = ats::Result::DryRun;
  } else {
    // A persistent record prevents duplicate actuation after a receiver reset.
    if (prefs.putULong64("last_event", p.event) != sizeof(uint64_t)) {
      ATS_LOG("error: NVS write failed; relay not activated"); return;
    }
    lastEvent = p.event;
    activateRelay();
    result = ats::Result::Accepted;
  }
  currentEvent = p.event;
  acceptedAt = millis();
  const bool queued = ats::send(ats::ack(currentEvent, result));
  ATS_LOG("result=%u (1=relay active, 2=duplicate, 3=dry run) ACK enqueue=%s window=%lu ms",
      static_cast<unsigned>(result), queued ? "OK" : "FAILED",
      static_cast<unsigned long>(ats_config::pulseMs));
  (void)queued;
}
}

void setup() {
  releaseRelay();
  // Configure OFF before releasing a hold retained from the previous sleep.
  gpio_hold_dis(static_cast<gpio_num_t>(ats_config::relayPin));
#ifdef ATS_DEBUG
  Serial.begin(115200);
  const uint32_t started = millis();
  while (!Serial && static_cast<uint32_t>(millis() - started) < 3000) delay(10);
#endif
  ATS_LOG("ATS receiver boot configured=%u relay_enabled=%u active_high=%u OFF=%u",
      ats_config::configured, ats_config::relayEnabled, ats_config::relayActiveHigh, ats_config::relayOffLevel);
#ifdef ATS_DEBUG
  scanWifi();
#endif
  if (!ats_config::configured) { sleepNow(); return; }
  if (!prefs.begin("ats", false)) { ATS_LOG("error: NVS open failed"); sleepNow(); return; }
  lastEvent = prefs.getULong64("last_event", 0);
  if (!ats::begin(ats::Role::Receiver)) { sleepNow(); return; }
}

void loop() {
  if (currentEvent && static_cast<uint32_t>(millis() - acceptedAt) >= ats_config::pulseMs) {
    releaseRelay(); // Switch OFF before potentially slow USB diagnostics.
    ATS_LOG("event window ended; relay OFF level=%u", ats_config::relayOffLevel);
    sleepNow();
    return;
  }
#ifdef ATS_DEBUG
  static uint32_t lastStatus = 0;
  if (static_cast<uint32_t>(millis() - lastStatus) >= 5000) {
    lastStatus = millis();
    ATS_LOG("alive state=%s relay=%s GPIO4=%u", currentEvent ? "event active" : "waiting for ACTIVATE",
        relayActive ? "ON" : "OFF", relayActive ? ats_config::relayOnLevel : ats_config::relayOffLevel);
  }
#endif
  ats::Packet p;
  // Poll one packet per pass so a flood cannot postpone releasing the relay.
  if (ats::receive(p)) handleRequest(p);
  delay(1);
}
