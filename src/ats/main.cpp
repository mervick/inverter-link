#include <Arduino.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include "ats_config.h"
#include "ats_link.h"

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
  esp_deep_sleep_start();
}
void handleRequest(const ats::Packet &p) {
  if (p.kind != ats::Kind::Activate) return;
  if (currentEvent) {
    if (p.event == currentEvent) ats::send(ats::ack(currentEvent, result));
    return; // never extend the pulse or accept another event during this power cycle
  }

  if (p.event == lastEvent && ats_config::relayEnabled) {
    // Last request was recorded before actuation; don't repeat it after a brownout.
    result = ats::Result::Duplicate;
  } else if (!ats_config::relayEnabled) {
    result = ats::Result::DryRun;
  } else {
    // A persistent record prevents duplicate actuation after a receiver reset.
    if (prefs.putULong64("last_event", p.event) != sizeof(uint64_t)) return;
    lastEvent = p.event;
    activateRelay();
    result = ats::Result::Accepted;
  }
  currentEvent = p.event;
  acceptedAt = millis();
  ats::send(ats::ack(currentEvent, result));
}
}

void setup() {
  releaseRelay();
  if (!ats_config::configured) { sleepNow(); return; }
  if (!prefs.begin("ats", false)) { sleepNow(); return; }
  lastEvent = prefs.getULong64("last_event", 0);
  if (!ats::begin(ats::Role::Receiver)) { sleepNow(); return; }
}

void loop() {
  if (currentEvent && static_cast<uint32_t>(millis() - acceptedAt) >= ats_config::pulseMs) {
    sleepNow();
    return;
  }
  ats::Packet p;
  // Poll one packet per pass so a flood cannot postpone releasing the relay.
  if (ats::receive(p)) handleRequest(p);
  delay(1);
}
