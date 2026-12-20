#include <Arduino.h>
#include <esp_system.h>
#include <string.h>
#include "ats_config.h"
#include "ats_debug.h"
#include "ats_link.h"

namespace {
bool ready = false;
bool acknowledged = false;
uint8_t currentChannel = ats_config::channel;
#ifdef ATS_DEBUG_RECEIVER_ROLE
constexpr ats::Role role = ats::Role::Receiver;
constexpr const char *roleName = "receiver";
#else
constexpr ats::Role role = ats::Role::Station;
constexpr const char *roleName = "station";
#endif
uint64_t newEvent() {
  const uint64_t value = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
  return value ? value : 1;
}
uint64_t event = 0;
char command[32];
size_t length = 0;
bool overflow = false;

void printStatus() {
  ATS_LOG("peer-debug role=%s awake ESP-NOW=%s channel=%u event=%016llX ACK=%s",
      roleName, ready ? "ready" : "FAILED", currentChannel,
      static_cast<unsigned long long>(event), acknowledged ? "received" : "not received");
}

void handleCommand() {
  command[length] = '\0';
  if (strcmp(command, "send") == 0) {
    if (!ready) {
      ATS_LOG("cannot send: ESP-NOW setup failed; inspect boot log");
      return;
    }
    event = newEvent();
    acknowledged = false;
    const ats::Packet probe{ats::MAGIC, ats::VERSION, ats::Kind::Probe, ats::Result::None, 0, event};
    const bool queued = ats::send(probe);
    ATS_LOG("manual PROBE event=%016llX enqueue=%s",
        static_cast<unsigned long long>(event), queued ? "OK" : "FAILED");
  } else if (strncmp(command, "power ", 6) == 0) {
    unsigned power = 0;
    char extra;
    if (sscanf(command, "power %u %c", &power, &extra) != 1 || power < 2 || power > 20) {
      ATS_LOG("use power 2..20 (dBm; driver may quantize the setting)");
    } else if (!ats::debugSetPower(static_cast<uint8_t>(power))) {
      ATS_LOG("power change failed");
    }
  } else if (strncmp(command, "channel ", 8) == 0) {
    unsigned channel = 0;
    char extra;
    if (sscanf(command, "channel %u %c", &channel, &extra) != 1 || channel < 1 || channel > 13) {
      ATS_LOG("use channel 1..13");
    } else if (ats::debugSetChannel(static_cast<uint8_t>(channel))) {
      currentChannel = channel;
      acknowledged = false;
      event = 0;
      printStatus();
    } else { ATS_LOG("channel change failed"); }
  } else if (strcmp(command, "status") == 0) {
    printStatus();
  } else if (strcmp(command, "help") == 0) {
    ATS_LOG("commands: send, channel 1..13, power 2..20, status, help; Enter to submit");
  } else if (length) {
    ATS_LOG("unknown command; use send, channel 1..13, power 2..20, status, help");
  }
}
}

void setup() {
  Serial.begin(115200);
  const uint32_t started = millis();
  while (!Serial && static_cast<uint32_t>(millis() - started) < 3000) delay(10);
  ATS_LOG("peer-debug role=%s: encrypted ESP-NOW only; stays awake; no inverter/relay control", roleName);
  ready = ats::begin(role);
  // This station reproduced one-way loss at 18-20 dBm; 14 dBm passed
  // repeated encrypted round trips. Keep the bench workaround scoped here.
  if (ready && role == ats::Role::Station && !ats::debugSetPower(14)) {
    ATS_LOG("warning: could not apply station bench power limit");
  }
  printStatus();
  ATS_LOG("commands: send, channel 1..13, power 2..20, status, help; send transmits PROBE only");
}

void loop() {
  ats::Packet packet;
  if (ats::receive(packet)) {
    if (packet.kind == ats::Kind::Probe) {
      ATS_LOG("PROBE received event=%016llX; replying", static_cast<unsigned long long>(packet.event));
      const ats::Packet reply{ats::MAGIC, ats::VERSION, ats::Kind::ProbeAck, ats::Result::None, 0, packet.event};
      const bool queued = ats::send(reply);
      ATS_LOG("PROBE_ACK enqueue=%s", queued ? "OK" : "FAILED");
    } else if (packet.kind == ats::Kind::ProbeAck && event && packet.event == event) {
      acknowledged = true;
      ATS_LOG("matching PROBE_ACK received event=%016llX", static_cast<unsigned long long>(event));
    } else {
      ATS_LOG("ignored packet kind=%u event=%016llX: not a matching probe reply",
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
