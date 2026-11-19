#pragma once

#include <Arduino.h>
#include <RadioLib.h>

extern CC1101 radio;

// Initialize the SPI bus and CC1101 without enabling transmission.
int16_t initializeRadio();

// Configure and start raw asynchronous receive mode.
int16_t startRawReceive(float frequencyMHz, bool ook, float bandwidthKHz);
