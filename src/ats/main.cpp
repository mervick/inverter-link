#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include "ats_config.h"
#include "ats_link.h"
#include "ats_debug.h"

namespace {
constexpr uint32_t LISTEN_MS = 3000;
constexpr uint64_t SLEEP_US = 120ULL * 1000000;
uint32_t listeningAt = 0;
bool eventActive = false;
ats::Result result = ats::Result::None;
uint32_t acceptedAt = 0;
bool relayActive = false;

void releaseRelay() {
  pinMode(ats_config::relayPin, INPUT); // Hi-Z, no internal pull or driven level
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
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(SLEEP_US));
  ATS_LOG("entering deep sleep for 120 seconds; timer wake enabled");
#ifdef ATS_DEBUG
  Serial.flush();
#endif
  esp_deep_sleep_start();
}
void handleRequest(const ats::Packet &p) {
  ATS_LOG("packet kind=%u event=%016llX", static_cast<unsigned>(p.kind),
      static_cast<unsigned long long>(p.event));
  if (p.kind != ats::Kind::Activate) { ATS_LOG("ignored: expected ACTIVATE"); return; }
  if (!eventActive) {
    result = ats_config::relayEnabled ? ats::Result::Accepted : ats::Result::DryRun;
    if (ats_config::relayEnabled) activateRelay();
    acceptedAt = millis();
    eventActive = true;
  }
  // ACK every request during this window; never extend the pulse.
  // No event history is retained across timer wakes or power cycles.

  const bool queued = ats::send(ats::ack(p.event, result));
  ATS_LOG("result=%u (1=relay active, 3=dry run) ACK enqueue=%s window=%lu ms",
      static_cast<unsigned>(result), queued ? "OK" : "FAILED",
      static_cast<unsigned long>(ats_config::pulseMs));
  (void)queued;
}
}

void setup() {
  // No driven level or internal pull until an ACTIVATE request is accepted.
  pinMode(ats_config::relayPin, INPUT);
  gpio_hold_dis(static_cast<gpio_num_t>(ats_config::relayPin));
  gpio_deep_sleep_hold_dis();
#ifdef ATS_DEBUG
  Serial.begin(115200);
  const uint32_t started = millis();
  while (!Serial && static_cast<uint32_t>(millis() - started) < 3000) delay(10);
#endif
  ATS_LOG("ATS receiver boot configured=%u relay_enabled=%u GPIO4=INPUT (Hi-Z, no pulls)",
      ats_config::configured, ats_config::relayEnabled);
  if (!ats_config::configured) { sleepNow(); return; }
  if (!ats::begin(ats::Role::Receiver)) { sleepNow(); return; }
  listeningAt = millis();
}

void loop() {
  if (eventActive && static_cast<uint32_t>(millis() - acceptedAt) >= ats_config::pulseMs) {
    releaseRelay(); // Switch OFF before potentially slow USB diagnostics.
    ATS_LOG("event window ended; GPIO4 released to INPUT (Hi-Z)");
    sleepNow();
    return;
  }
  if (!eventActive && static_cast<uint32_t>(millis() - listeningAt) >= LISTEN_MS) {
    ATS_LOG("3-second receive window ended without ACTIVATE");
    sleepNow();
    return;
  }
#ifdef ATS_DEBUG
  static uint32_t lastStatus = 0;
  if (static_cast<uint32_t>(millis() - lastStatus) >= 5000) {
    lastStatus = millis();
    ATS_LOG("alive state=%s relay=%s GPIO4=%s", eventActive ? "event active" : "waiting for ACTIVATE",
        relayActive ? "ON" : "OFF", !relayActive ? "Hi-Z" :
        (ats_config::relayOnLevel ? "HIGH" : "LOW"));
  }
#endif
  ats::Packet p;
  // Poll one packet per pass so a flood cannot postpone releasing the relay.
  if (ats::receive(p)) handleRequest(p);
  delay(1);
}
