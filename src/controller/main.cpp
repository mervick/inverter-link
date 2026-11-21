#include <Arduino.h>
#include <string.h>
#include "board_pins.h"
#include "radio_device.h"

static bool radioReady = false;

namespace {
constexpr float ON_FREQUENCY_MHZ = 433.92f;
constexpr uint32_t ON_PAYLOAD = 0x5E1405;
constexpr uint32_t OFF_PAYLOAD = 0x5E140B;
constexpr uint8_t ON_PAYLOAD_BITS = 24;
constexpr uint8_t COMMAND_REPETITIONS = 20;
constexpr uint16_t SHORT_PULSE_US = 400;
constexpr uint16_t LONG_PULSE_US = 1225;
constexpr uint16_t FRAME_GAP_US = 12300;

void sendLevel(bool high, uint16_t durationUs) {
  digitalWrite(PIN_CC1101_GDO0, high ? HIGH : LOW);
  delayMicroseconds(durationUs);
}

int16_t transmitPayload20(uint32_t payload) {
  int16_t state = startRawOokTransmit(ON_FREQUENCY_MHZ);
  if (state != RADIOLIB_ERR_NONE) return state;

  delayMicroseconds(500);
  for (uint8_t repetition = 0; repetition < COMMAND_REPETITIONS; ++repetition) {
    for (int8_t bit = ON_PAYLOAD_BITS - 1; bit >= 0; --bit) {
      const bool one = (payload & (1UL << bit)) != 0;
      sendLevel(true, one ? LONG_PULSE_US : SHORT_PULSE_US);
      sendLevel(false, one ? SHORT_PULSE_US : LONG_PULSE_US);
    }
    sendLevel(true, SHORT_PULSE_US);
    digitalWrite(PIN_CC1101_GDO0, LOW);
    if (repetition + 1 < COMMAND_REPETITIONS) delayMicroseconds(FRAME_GAP_US);
  }

  state = radio.standby();
  pinMode(PIN_CC1101_GDO0, INPUT);
  return state;
}
}

static void printStatus() {
  Serial.printf(
    "{\"type\":\"status\",\"firmware\":\"controller\",\"radio_ready\":%s,"
    "\"protocol_configured\":true,\"transmit_enabled\":true,"
    "\"commands\":[\"on\",\"off\"]}\n",
    radioReady ? "true" : "false"
  );
}

void setup() {
  Serial.begin(115200);
  delay(700);

  const int16_t state = initializeRadio();
  radioReady = state == RADIOLIB_ERR_NONE;
  Serial.printf("{\"type\":\"boot\",\"firmware\":\"controller\",\"radio_status\":%d}\n", state);
  printStatus();
}

void loop() {
  if (!Serial.available()) {
    delay(10);
    return;
  }

  String command = Serial.readStringUntil('\n');
  command.trim();
  command.toLowerCase();

  if (command == "status") {
    printStatus();
  } else if (command == "help") {
    Serial.println("{\"type\":\"help\",\"commands\":[\"status\",\"on\",\"off\"]}");
  } else if (command == "on" || command == "off") {
    if (!radioReady) {
      Serial.println("{\"type\":\"error\",\"reason\":\"radio_not_ready\",\"transmitted\":false}");
      return;
    }
    const char *commandName = command == "on" ? "on" : "off";
    const uint32_t payload = command == "on" ? ON_PAYLOAD : OFF_PAYLOAD;
    Serial.printf("{\"type\":\"transmit_started\",\"command\":\"%s\",\"repetitions\":20}\n", commandName);
    const int16_t state = transmitPayload20(payload);
    if (state == RADIOLIB_ERR_NONE) {
      Serial.printf("{\"type\":\"transmit_complete\",\"command\":\"%s\",\"repetitions\":20}\n", commandName);
    } else {
      Serial.printf("{\"type\":\"error\",\"reason\":\"transmit_failed\",\"code\":%d}\n", state);
    }
  } else if (command == "toggle") {
    Serial.println("{\"type\":\"error\",\"reason\":\"protocol_not_configured\",\"transmitted\":false}");
  } else if (command.length()) {
    Serial.println("{\"type\":\"error\",\"reason\":\"unknown_command\"}");
  }
}
