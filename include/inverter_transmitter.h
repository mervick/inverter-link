#pragma once

#include <stdint.h>

enum class InverterCommand : uint8_t {
  On,
  Off,
};

constexpr uint8_t INVERTER_COMMAND_REPETITIONS = 20;

// Send one complete 20-frame RF command, then return CC1101 to standby.
int16_t transmitInverterCommand(InverterCommand command);
