#pragma once
#include <stdint.h>

#if __has_include("ats_config.local.h")
#include "ats_config.local.h"
#endif

#ifndef ATS_CONFIGURED
#define ATS_CONFIGURED 0
#define ATS_STATION_MAC {0, 0, 0, 0, 0, 0}
#define ATS_RECEIVER_MAC {0, 0, 0, 0, 0, 0}
#define ATS_PMK {0}
#define ATS_LMK {0}
#define ATS_RELAY_ENABLED 1
#define ATS_CHANNEL 1
#endif

#ifndef ATS_RELAY_ACTIVE_HIGH
#define ATS_RELAY_ACTIVE_HIGH 0
#endif

namespace ats_config {
constexpr bool configured = ATS_CONFIGURED != 0;
constexpr bool relayEnabled = ATS_RELAY_ENABLED != 0;
constexpr uint8_t stationMac[6] = ATS_STATION_MAC;
constexpr uint8_t receiverMac[6] = ATS_RECEIVER_MAC;
constexpr uint8_t pmk[16] = ATS_PMK;
constexpr uint8_t lmk[16] = ATS_LMK;
constexpr uint8_t channel = ATS_CHANNEL;
// Verified on the station: higher Wi-Fi power caused one-way ESP-NOW loss.
constexpr int8_t stationTxPowerDbm = 14;
constexpr uint8_t relayPin = 4;
constexpr bool relayActiveHigh = ATS_RELAY_ACTIVE_HIGH != 0;
constexpr uint8_t relayOnLevel = relayActiveHigh ? 1 : 0;
constexpr uint8_t relayOffLevel = relayActiveHigh ? 0 : 1;
static_assert(ATS_RELAY_ACTIVE_HIGH == 0 || ATS_RELAY_ACTIVE_HIGH == 1, "Invalid relay polarity");
constexpr uint32_t pulseMs = 10000;
static_assert(channel >= 1 && channel <= 13, "Invalid ESP-NOW channel");
}
