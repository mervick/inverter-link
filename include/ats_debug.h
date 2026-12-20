#pragma once
#include <Arduino.h>

#ifdef ATS_DEBUG
#define ATS_LOG(...) do { Serial.printf("[%lu ms] ", static_cast<unsigned long>(millis())); Serial.printf(__VA_ARGS__); Serial.println(); } while (0)
#else
#define ATS_LOG(...) do {} while (0)
#endif
