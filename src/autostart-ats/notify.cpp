#include <Arduino.h>
#include <esp_system.h>
#include "ats_link.h"
#include "ats_sender.h"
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
    if (ats::matchingAck(packet, event)) return true;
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
  if (!ats::begin(ats::Role::Station)) return;
  // The radio is now running; the hardware RNG has entropy.
  uint64_t event = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
  if (!event) event = 1;
  const ats::Packet packet = ats::request(event);

  // Count the 5-second readiness delay from completion of the initial CC1101 bursts.
  while (withinBudget(started) &&
         static_cast<uint32_t>(millis() - started) < INVERTER_READY_MS) delay(5);

  for (unsigned attempt = 0; attempt < 4 && withinBudget(started); ++attempt) {
    if (receivedAck(event)) break;
    if (attempt == 2) {
      // Two unanswered requests: try one more 20-frame ON burst, then allow boot time.
      transmitInverterCommand(InverterCommand::On);
      const uint32_t retryEnded = millis();
      if (waitForAck(event, started, retryEnded, INVERTER_READY_MS)) break;
      if (!withinBudget(started)) break;
    }
    ats::send(packet);
    if (waitForAck(event, started, millis(), ACK_WAIT_MS)) break;
  }
  ats::end();
}
