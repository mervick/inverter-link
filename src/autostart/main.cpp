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
#ifdef AUTOSTART_WITH_ATS
constexpr uint32_t BURST_DELAY_MS = 1000;
constexpr unsigned BURST_COUNT = 3;
#else
constexpr uint32_t BURST_DELAY_MS = 3000;
constexpr unsigned BURST_COUNT = 2;
#endif

void sleepRadio(bool radioReady) {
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
}

void enterDeepSleep() {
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
    sleepRadio(false);
    enterDeepSleep();
    return;
  }

  for (unsigned batch = 1; batch <= BURST_COUNT; ++batch) {
    if (batch > 1) delay(BURST_DELAY_MS);
#ifdef AUTOSTART_DEBUG
    Serial.printf("{\"type\":\"transmit_started\",\"batch\":%u,\"command\":\"on\",\"repetitions\":20}\n", batch);
#endif
    const int16_t status = transmitInverterCommand(InverterCommand::On);
#ifdef AUTOSTART_DEBUG
    Serial.printf("{\"type\":\"transmit_finished\",\"batch\":%u,\"status\":%d}\n", batch, status);
#else
    (void)status;
#endif
  }

  sleepRadio(true);

#ifdef AUTOSTART_WITH_ATS
  delay(1000);
  notifyAts();
#endif

  enterDeepSleep();
}

void loop() {}
