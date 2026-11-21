#include <Arduino.h>
#include <string.h>
#include "board_pins.h"
#include "radio_device.h"
#include "inverter_transmitter.h"

static bool radioReady = false;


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
    const InverterCommand action = command == "on" ? InverterCommand::On : InverterCommand::Off;
    Serial.printf("{\"type\":\"transmit_started\",\"command\":\"%s\",\"repetitions\":20}\n", commandName);
    const int16_t state = transmitInverterCommand(action);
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
