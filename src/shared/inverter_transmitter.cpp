#include <Arduino.h>
#include "board_pins.h"
#include "inverter_transmitter.h"
#include "radio_device.h"

namespace {
constexpr float COMMAND_FREQUENCY_MHZ = 433.92f;
constexpr uint32_t ON_PAYLOAD = 0x5E1405;
constexpr uint32_t OFF_PAYLOAD = 0x5E140B;
constexpr uint8_t PAYLOAD_BITS = 24;
constexpr uint16_t SHORT_PULSE_US = 400;
constexpr uint16_t LONG_PULSE_US = 1225;
constexpr uint16_t FRAME_GAP_US = 12300;

void sendLevel(bool high, uint16_t durationUs) {
  digitalWrite(PIN_CC1101_GDO0, high ? HIGH : LOW);
  delayMicroseconds(durationUs);
}
}

int16_t transmitInverterCommand(InverterCommand command) {
  const uint32_t payload = command == InverterCommand::On ? ON_PAYLOAD : OFF_PAYLOAD;
  int16_t state = startRawOokTransmit(COMMAND_FREQUENCY_MHZ);
  if (state != RADIOLIB_ERR_NONE) {
    radio.standby();
    pinMode(PIN_CC1101_GDO0, INPUT);
    return state;
  }

  delayMicroseconds(500);
  for (uint8_t repetition = 0; repetition < INVERTER_COMMAND_REPETITIONS; ++repetition) {
    for (int8_t bit = PAYLOAD_BITS - 1; bit >= 0; --bit) {
      const bool one = (payload & (1UL << bit)) != 0;
      sendLevel(true, one ? LONG_PULSE_US : SHORT_PULSE_US);
      sendLevel(false, one ? SHORT_PULSE_US : LONG_PULSE_US);
    }
    sendLevel(true, SHORT_PULSE_US);
    digitalWrite(PIN_CC1101_GDO0, LOW);
    if (repetition + 1 < INVERTER_COMMAND_REPETITIONS) {
      delayMicroseconds(FRAME_GAP_US);
    }
  }

  state = radio.standby();
  pinMode(PIN_CC1101_GDO0, INPUT);
  return state;
}
