#pragma once

// All pin numbers are ESP32 GPIO numbers, not header positions.
// Verify the labels on your specific board and CC1101 module.
#if defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr int PIN_CC1101_SCK = 5;
constexpr int PIN_CC1101_MISO = 7;
constexpr int PIN_CC1101_MOSI = 6;
constexpr int PIN_CC1101_CS = 4;
constexpr int PIN_CC1101_GDO0 = 3;
#else
#error Unsupported ESP32 target
#endif
