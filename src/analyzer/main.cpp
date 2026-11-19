#include <Arduino.h>
#include <RadioLib.h>
#include "board_pins.h"
#include "radio_device.h"

namespace {
constexpr uint16_t QUEUE_SIZE = 2048;
constexpr uint16_t MAX_PULSES = 512;
uint32_t queueTimes[QUEUE_SIZE];
uint8_t queueLevels[QUEUE_SIZE];
volatile uint16_t queueHead = 0;
volatile uint16_t queueTail = 0;
volatile uint32_t droppedEdges = 0;
portMUX_TYPE queueMux = portMUX_INITIALIZER_UNLOCKED;

int32_t pulses[MAX_PULSES];
uint16_t pulseCount = 0;
uint32_t previousEdge = 0;
uint8_t previousLevel = 0;

float frequencyMHz = 433.92f;
float bandwidthKHz = 270.0f;
bool ookMode = true;
uint32_t gapUs = 12000;
uint16_t minPulses = 16;
bool receiving = false;
String commandBuffer;

void IRAM_ATTR onGdoEdge() {
  const uint32_t time = micros();
  const uint8_t level = static_cast<uint8_t>(digitalRead(PIN_CC1101_GDO0));

  portENTER_CRITICAL_ISR(&queueMux);
  const uint16_t next = (queueHead + 1) % QUEUE_SIZE;
  if (next == queueTail) {
    ++droppedEdges;
  } else {
    queueTimes[queueHead] = time;
    queueLevels[queueHead] = level;
    queueHead = next;
  }
  portEXIT_CRITICAL_ISR(&queueMux);
}

bool popEdge(uint32_t &time, uint8_t &level) {
  portENTER_CRITICAL(&queueMux);
  if (queueTail == queueHead) {
    portEXIT_CRITICAL(&queueMux);
    return false;
  }
  time = queueTimes[queueTail];
  level = queueLevels[queueTail];
  queueTail = (queueTail + 1) % QUEUE_SIZE;
  portEXIT_CRITICAL(&queueMux);
  return true;
}

void clearCapture() {
  portENTER_CRITICAL(&queueMux);
  queueHead = queueTail = 0;
  droppedEdges = 0;
  portEXIT_CRITICAL(&queueMux);
  previousEdge = 0;
  previousLevel = 0;
  pulseCount = 0;
}

void emitCapture(bool truncated) {
  if (pulseCount < minPulses) {
    pulseCount = 0;
    return;
  }
  Serial.printf(
    "{\"type\":\"capture\",\"uptime_ms\":%lu,\"frequency_mhz\":%.3f,"
    "\"modulation\":\"%s\",\"truncated\":%s,\"pulses_us\":[",
    static_cast<unsigned long>(millis()), frequencyMHz,
    ookMode ? "ook" : "fsk", truncated ? "true" : "false"
  );
  for (uint16_t i = 0; i < pulseCount; ++i) {
    if (i) Serial.print(',');
    Serial.print(pulses[i]);
  }
  Serial.println("]}");
  pulseCount = 0;
}

void printStatus() {
  Serial.printf(
    "{\"type\":\"status\",\"firmware\":\"analyzer\",\"receiving\":%s,"
    "\"frequency_mhz\":%.3f,\"modulation\":\"%s\","
    "\"bandwidth_khz\":%.0f,\"gap_us\":%lu,\"min_pulses\":%u}\n",
    receiving ? "true" : "false", frequencyMHz, ookMode ? "ook" : "fsk",
    bandwidthKHz, static_cast<unsigned long>(gapUs), minPulses
  );
}

void stopReceiver() {
  detachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0));
  receiving = false;
  radio.standby();
  clearCapture();
}

bool configureReceiver(float newFrequency, bool newOok, float newBandwidth) {
  stopReceiver();
  const int16_t state = startRawReceive(newFrequency, newOok, newBandwidth);
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("{\"type\":\"error\",\"reason\":\"radio_configuration_failed\",\"code\":%d}\n", state);
    return false;
  }

  frequencyMHz = newFrequency;
  ookMode = newOok;
  bandwidthKHz = newBandwidth;
  pinMode(PIN_CC1101_GDO0, INPUT);
  clearCapture();
  attachInterrupt(digitalPinToInterrupt(PIN_CC1101_GDO0), onGdoEdge, CHANGE);
  receiving = true;
  printStatus();
  return true;
}

void handleCommand(String command) {
  command.trim();
  command.toLowerCase();
  if (command == "status") {
    printStatus();
  } else if (command == "help") {
    Serial.println("{\"type\":\"help\",\"commands\":[\"status\",\"freq 433.92\",\"mode ook\",\"mode fsk\",\"bw 270\",\"gap 12000\",\"min 16\"]}");
  } else if (command.startsWith("freq ")) {
    const float value = command.substring(5).toFloat();
    configureReceiver(value, ookMode, bandwidthKHz);
  } else if (command == "mode ook" || command == "mode fsk") {
    configureReceiver(frequencyMHz, command == "mode ook", bandwidthKHz);
  } else if (command.startsWith("bw ")) {
    const float value = command.substring(3).toFloat();
    configureReceiver(frequencyMHz, ookMode, value);
  } else if (command.startsWith("gap ")) {
    const long value = command.substring(4).toInt();
    if (value >= 2000 && value <= 100000) {
      gapUs = value;
      printStatus();
    } else {
      Serial.println("{\"type\":\"error\",\"reason\":\"invalid_gap\"}");
    }
  } else if (command.startsWith("min ")) {
    const long value = command.substring(4).toInt();
    if (value >= 1 && value <= MAX_PULSES) {
      minPulses = value;
      printStatus();
    } else {
      Serial.println("{\"type\":\"error\",\"reason\":\"invalid_min\"}");
    }
  } else if (command.length()) {
    Serial.println("{\"type\":\"error\",\"reason\":\"unknown_command\"}");
  }
}

void consumeEdges() {
  uint32_t time = 0;
  uint8_t level = 0;
  while (popEdge(time, level)) {
    if (previousEdge) {
      const uint32_t duration = time - previousEdge;
      if (duration >= gapUs) {
        emitCapture(false);
      } else if (duration > 0) {
        if (pulseCount >= MAX_PULSES) emitCapture(true);
        pulses[pulseCount++] = previousLevel ? static_cast<int32_t>(duration)
                                             : -static_cast<int32_t>(duration);
      }
    }
    previousEdge = time;
    previousLevel = level;
  }

  if (previousEdge && static_cast<uint32_t>(micros() - previousEdge) >= gapUs) {
    emitCapture(false);
    previousEdge = 0;
  }

  portENTER_CRITICAL(&queueMux);
  const uint32_t dropped = droppedEdges;
  droppedEdges = 0;
  portEXIT_CRITICAL(&queueMux);
  if (dropped) {
    Serial.printf("{\"type\":\"overflow\",\"dropped_edges\":%lu}\n",
                  static_cast<unsigned long>(dropped));
  }
}

void pollCommands() {
  while (Serial.available()) {
    const char ch = static_cast<char>(Serial.read());
    if (ch == '\r') continue;
    if (ch == '\n') {
      handleCommand(commandBuffer);
      commandBuffer = "";
    } else if (commandBuffer.length() < 80) {
      commandBuffer += ch;
    }
  }
}
}

void setup() {
  Serial.begin(115200);
  delay(700);
  const int16_t state = initializeRadio();
  Serial.printf("{\"type\":\"boot\",\"firmware\":\"analyzer\",\"radio_status\":%d}\n", state);
  if (state != RADIOLIB_ERR_NONE) {
    Serial.println("{\"type\":\"error\",\"reason\":\"cc1101_not_initialized\"}");
    return;
  }
  configureReceiver(frequencyMHz, ookMode, bandwidthKHz);
}

void loop() {
  pollCommands();
  if (receiving) consumeEdges();
  delay(1);
}
