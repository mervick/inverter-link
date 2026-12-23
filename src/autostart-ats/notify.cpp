#include <Arduino.h>
#include <esp_system.h>
#include "ats_link.h"
#include "ats_sender.h"
#include "ats_debug.h"

namespace {
constexpr uint32_t TOTAL_TIMEOUT_MS = 180000;
constexpr uint32_t REQUEST_INTERVAL_MS = 300;

bool receivedAck(uint64_t event) {
  ats::Packet packet;
  // Bound time spent draining the queue, even under repeated incoming packets.
  for (int i = 0; i < 8 && ats::receive(packet); ++i) {
    if (ats::matchingAck(packet, event)) {
      ATS_LOG("matching ACK received event=%016llX result=%u (1=accepted, 2=duplicate, 3=dry run)",
          static_cast<unsigned long long>(event), static_cast<unsigned>(packet.result));
      return true;
    }
    ATS_LOG("ignored packet: not a matching ACK kind=%u event=%016llX",
        static_cast<unsigned>(packet.kind), static_cast<unsigned long long>(packet.event));
  }
  return false;
}
}

void notifyAts() {
  ATS_LOG("station: starting ESP-NOW; CC1101 already asleep");
  if (!ats::begin(ats::Role::Station)) {
    ATS_LOG("station: ESP-NOW setup failed; no request sent");
    ats::end();
    return;
  }
  uint64_t event = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
  if (!event) event = 1;
  const ats::Packet packet = ats::request(event);
  bool acknowledged = false;
  // Start the budget at the first request, not during CC1101/Wi-Fi startup.
  const uint32_t started = millis();
  uint32_t lastSent = started;
  unsigned attempt = 0;
  while (static_cast<uint32_t>(millis() - started) < TOTAL_TIMEOUT_MS) {
    if (receivedAck(event)) { acknowledged = true; break; }
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - started) >= TOTAL_TIMEOUT_MS) break;
    if (!attempt || static_cast<uint32_t>(now - lastSent) >= REQUEST_INTERVAL_MS) {
      lastSent = now;
      ++attempt;
      const bool queued = ats::send(packet);
      ATS_LOG("station: ACTIVATE attempt=%u enqueue=%s", attempt, queued ? "OK" : "FAILED");
      (void)queued;
    }
    delay(1);
  }
  ATS_LOG("station: exchange finished ACK=%s elapsed=%lu ms", acknowledged ? "received" : "NOT received",
      static_cast<unsigned long>(millis() - started));
  (void)acknowledged;
  ats::end();
}
