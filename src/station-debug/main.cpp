#include <Arduino.h>
#include <esp_system.h>
#include <string.h>
#include "ats_config.h"
#include "ats_debug.h"
#include "ats_link.h"

namespace {
bool ready = false;
bool acknowledged = false;
uint64_t event = 0;
char command[32];
size_t length = 0;
bool overflow = false;

void printStatus() {
  ATS_LOG("station-debug awake ESP-NOW=%s channel=%u event=%016llX ACK=%s",
      ready ? "ready" : "FAILED", ats_config::channel,
      static_cast<unsigned long long>(event), acknowledged ? "received" : "not received");
}

void handleCommand() {
  command[length] = '\0';
  if (strcmp(command, "send") == 0) {
    if (!ready) {
      ATS_LOG("cannot send: ESP-NOW setup failed; inspect boot log");
      return;
    }
    const bool queued = ats::send(ats::request(event));
    ATS_LOG("manual ACTIVATE event=%016llX enqueue=%s (same event on every send)",
        static_cast<unsigned long long>(event), queued ? "OK" : "FAILED");
  } else if (strcmp(command, "status") == 0) {
    printStatus();
  } else if (strcmp(command, "help") == 0) {
    ATS_LOG("commands: send, status, help; Enter to submit; reset creates a new event");
  } else if (length) {
    ATS_LOG("unknown command; use send, status, help");
  }
}
}

void setup() {
  Serial.begin(115200);
  const uint32_t started = millis();
  while (!Serial && static_cast<uint32_t>(millis() - started) < 3000) delay(10);
  ATS_LOG("station-debug: ESP-NOW USB bench firmware; stays awake; CC1101 unused");
  ready = ats::begin(ats::Role::Station);
  if (ready) {
    event = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
    if (!event) event = 1;
  }
  printStatus();
  ATS_LOG("commands: send, status, help; send requests ACTIVATE on the ATS receiver");
}

void loop() {
  ats::Packet packet;
  if (ats::receive(packet)) {
    if (ats::matchingAck(packet, event)) {
      acknowledged = true;
      ATS_LOG("matching ACK received event=%016llX result=%u (1=accepted, 2=duplicate, 3=dry run)",
          static_cast<unsigned long long>(event), static_cast<unsigned>(packet.result));
    } else {
      ATS_LOG("ignored packet kind=%u event=%016llX: not a matching ACK",
          static_cast<unsigned>(packet.kind), static_cast<unsigned long long>(packet.event));
    }
  }
  // Limit serial work each pass so RX and heartbeat remain responsive.
  for (unsigned i = 0; i < 32 && Serial.available() > 0; ++i) {
    const int c = Serial.read();
    if (c < 0) break;
    if (c == '\r' || c == '\n') {
      if (overflow) { ATS_LOG("command too long"); }
      else handleCommand();
      length = 0;
      overflow = false;
    } else if (!overflow) {
      if (length < sizeof(command) - 1) command[length++] = static_cast<char>(c);
      else overflow = true;
    }
  }
  static uint32_t lastStatus = 0;
  if (static_cast<uint32_t>(millis() - lastStatus) >= 5000) {
    lastStatus = millis();
    printStatus();
  }
  delay(1);
}
