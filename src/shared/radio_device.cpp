#include <SPI.h>
#include "board_pins.h"
#include "radio_device.h"

CC1101 radio = new Module(PIN_CC1101_CS, PIN_CC1101_GDO0, RADIOLIB_NC, RADIOLIB_NC);

int16_t initializeRadio() {
  SPI.begin(PIN_CC1101_SCK, PIN_CC1101_MISO, PIN_CC1101_MOSI, PIN_CC1101_CS);
  int16_t state = radio.begin();
  if (state != RADIOLIB_ERR_NONE) {
    return state;
  }
  return radio.standby();
}

int16_t startRawReceive(float frequencyMHz, bool ook, float bandwidthKHz) {
  int16_t state = radio.standby();
  if (state != RADIOLIB_ERR_NONE) return state;

  state = radio.setFrequency(frequencyMHz);
  if (state != RADIOLIB_ERR_NONE) return state;

  state = radio.setRxBandwidth(bandwidthKHz);
  if (state != RADIOLIB_ERR_NONE) return state;

  state = radio.setOOK(ook);
  if (state != RADIOLIB_ERR_NONE) return state;

  return radio.receiveDirectAsync();
}
