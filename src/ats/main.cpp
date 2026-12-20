#include <Arduino.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include "ats_config.h"
#include "ats_link.h"
#include "ats_debug.h"

namespace {
Preferences prefs;
uint64_t lastEvent = 0;
uint64_t currentEvent = 0;
ats::Result result = ats::Result::None;
uint32_t acceptedAt = 0;

void releaseRelay() {
  pinMode(ats_config::relayPin, INPUT); // Hi-Z, no internal pulls
}
void activateRelay() {
  digitalWrite(ats_config::relayPin, LOW);
  pinMode(ats_config::relayPin, OUTPUT);
  digitalWrite(ats_config::relayPin, LOW);
}
void sleepNow() {
  releaseRelay();
  ats::end(); // ESP-NOW and Wi-Fi off; Bluetooth was never started
  prefs.end();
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
#ifdef ATS_DEBUG
  Serial.begin(115200);
  const uint32_t started = millis();
  while (!Serial && static_cast<uint32_t>(millis() - started) < 3000) delay(10);
#endif
  ATS_LOG("ATS receiver boot configured=%u relay_enabled=%u GPIO4=Hi-Z",
      ats_config::configured, ats_config::relayEnabled);
  if (!ats_config::configured) { sleepNow(); return; }
  if (!prefs.begin("ats", false)) { ATS_LOG("error: NVS open failed"); sleepNow(); return; }
  lastEvent = prefs.getULong64("last_event", 0);
  if (!ats::begin(ats::Role::Receiver)) { sleepNow(); return; }
}

void loop() {
  if (currentEvent && static_cast<uint32_t>(millis() - acceptedAt) >= ats_config::pulseMs) {
    releaseRelay(); // Release before potentially slow USB diagnostics.
    ATS_LOG("30-second window ended; relay released");
    sleepNow();
    return;
  }
#ifdef ATS_DEBUG
  static uint32_t lastStatus = 0;
  if (static_cast<uint32_t>(millis() - lastStatus) >= 5000) {
    lastStatus = millis();
    ATS_LOG("alive state=%s relay=%s", currentEvent ? "event active" : "waiting for ACTIVATE",
        result == ats::Result::Accepted ? "LOW" : "Hi-Z");
  }
#endif
  ats::Packet p;
  // Poll one packet per pass so a flood cannot postpone releasing the relay.
  if (ats::receive(p)) handleRequest(p);
  delay(1);
}
