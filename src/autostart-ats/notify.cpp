#include <Arduino.h>
#include <esp_system.h>
#include "ats_link.h"
#include "ats_sender.h"
#include "ats_debug.h"
#include "inverter_transmitter.h"

namespace {
constexpr uint32_t TOTAL_TIMEOUT_MS = 30000;
constexpr uint32_t INVERTER_READY_MS = 5000;
constexpr uint32_t ACK_WAIT_MS = 3000;

// Wrap-safe elapsed time; the timeout starts at the end of the normal second burst.
bool withinBudget(uint32_t started) {
  return static_cast<uint32_t>(millis() - started) < TOTAL_TIMEOUT_MS;
}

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

bool waitForAck(uint64_t event, uint32_t started, uint32_t intervalStarted, uint32_t interval) {
  while (withinBudget(started) &&
         static_cast<uint32_t>(millis() - intervalStarted) < interval) {
    if (receivedAck(event)) return true;
    delay(5);
  }
  return withinBudget(started) && receivedAck(event);
}
}

void notifyAts() {
  const uint32_t started = millis();
  ATS_LOG("station: starting ESP-NOW after second CC1101 burst");
  if (!ats::begin(ats::Role::Station)) {
    ATS_LOG("station: ESP-NOW setup failed; no request sent"); return;
  }
  // The radio is now running; the hardware RNG has entropy.
  uint64_t event = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
  if (!event) event = 1;
  const ats::Packet packet = ats::request(event);
  ATS_LOG("station: event=%016llX; waiting until 5 seconds after second burst",
      static_cast<unsigned long long>(event));
  bool acknowledged = false;

  // Count the 5-second readiness delay from completion of the initial CC1101 bursts.
  while (withinBudget(started) &&
         static_cast<uint32_t>(millis() - started) < INVERTER_READY_MS) delay(5);

  for (unsigned attempt = 0; attempt < 4 && withinBudget(started); ++attempt) {
    if (receivedAck(event)) { acknowledged = true; break; }
    if (attempt == 2) {
      // Two unanswered requests: try one more 20-frame ON burst, then allow boot time.
      ATS_LOG("station: no ACK after two attempts; extra CC1101 ON burst");
      const int16_t state = transmitInverterCommand(InverterCommand::On);
      ATS_LOG("station: extra CC1101 burst status=%d", state);
      (void)state;
      const uint32_t retryEnded = millis();
      if (waitForAck(event, started, retryEnded, INVERTER_READY_MS)) {
        acknowledged = true; break;
      }
      if (!withinBudget(started)) break;
    }
    const bool queued = ats::send(packet);
    ATS_LOG("station: ACTIVATE attempt=%u/4 enqueue=%s", attempt + 1, queued ? "OK" : "FAILED");
    (void)queued;
    if (waitForAck(event, started, millis(), ACK_WAIT_MS)) {
      acknowledged = true; break;
    }
    ATS_LOG("station: attempt=%u no matching ACK within wait/budget", attempt + 1);
  }
  ATS_LOG("station: exchange finished ACK=%s elapsed=%lu ms", acknowledged ? "received" : "NOT received",
      static_cast<unsigned long>(millis() - started));
  (void)acknowledged;
  ats::end();
}
