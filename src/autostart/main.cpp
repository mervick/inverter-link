#include <Arduino.h>
#include <SPI.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include "board_pins.h"
#include "inverter_transmitter.h"
#include "radio_device.h"
#ifdef AUTOSTART_WITH_ATS
#include "ats_sender.h"
#endif

namespace {
constexpr uint32_t SECOND_BURST_DELAY_MS = 3000;

void enterDeepSleep(bool radioReady) {
  if (radioReady) {
    const int16_t state = radio.sleep();
#ifdef AUTOSTART_DEBUG
    Serial.printf("{\"type\":\"radio_sleep\",\"status\":%d}\n", state);
#else
    (void)state;
#endif
  }

  pinMode(PIN_CC1101_GDO0, INPUT);
  SPI.end();

  // CSN must remain HIGH or the CC1101 may wake up in ESP deep sleep.
  digitalWrite(PIN_CC1101_CS, HIGH);
  pinMode(PIN_CC1101_CS, OUTPUT);
  gpio_hold_en(static_cast<gpio_num_t>(PIN_CC1101_CS));
  gpio_deep_sleep_hold_en();

#ifdef AUTOSTART_DEBUG
  Serial.println("{\"type\":\"deep_sleep\"}");
  Serial.flush();
#endif

  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  esp_deep_sleep_start();
}
}

void setup() {
#ifdef AUTOSTART_DEBUG
  Serial.begin(115200);
  delay(700);
#endif

  const int16_t state = initializeRadio();
#ifdef AUTOSTART_DEBUG
  Serial.printf("{\"type\":\"boot\",\"firmware\":\"autostart\",\"radio_status\":%d}\n", state);
#endif
  if (state != RADIOLIB_ERR_NONE) {
    // Do not waste battery continuously retrying an unresponsive radio.
    enterDeepSleep(false);
    return;
  }

#ifdef AUTOSTART_DEBUG
  Serial.println("{\"type\":\"transmit_started\",\"batch\":1,\"command\":\"on\",\"repetitions\":20}");
#endif
  const int16_t firstState = transmitInverterCommand(InverterCommand::On);
#ifdef AUTOSTART_DEBUG
  Serial.printf("{\"type\":\"transmit_finished\",\"batch\":1,\"status\":%d}\n", firstState);
#else
  (void)firstState;
#endif

  delay(SECOND_BURST_DELAY_MS);

#ifdef AUTOSTART_DEBUG
  Serial.println("{\"type\":\"transmit_started\",\"batch\":2,\"command\":\"on\",\"repetitions\":20}");
#endif
  const int16_t secondState = transmitInverterCommand(InverterCommand::On);
#ifdef AUTOSTART_DEBUG
  Serial.printf("{\"type\":\"transmit_finished\",\"batch\":2,\"status\":%d}\n", secondState);
#else
  (void)secondState;
#endif

#ifdef AUTOSTART_WITH_ATS
  notifyAts();
#endif

  enterDeepSleep(true);
}

void loop() {}
