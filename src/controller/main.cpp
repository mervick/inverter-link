#include <Arduino.h>
#include <string.h>
#include "radio_device.h"

static bool radioReady = false;

static void printStatus() {
  Serial.printf(
    "{\"type\":\"status\",\"firmware\":\"controller\",\"radio_ready\":%s,"
    "\"protocol_configured\":false,\"transmit_enabled\":false}\n",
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

  if (command == "status" || command == "help") {
    printStatus();
  } else if (command == "on" || command == "off" || command == "toggle") {
    // Fail closed until the inverter protocol is captured and verified.
    Serial.println("{\"type\":\"error\",\"reason\":\"protocol_not_configured\",\"transmitted\":false}");
  } else if (command.length()) {
    Serial.println("{\"type\":\"error\",\"reason\":\"unknown_command\"}");
  }
}
