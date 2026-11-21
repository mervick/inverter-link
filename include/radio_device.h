#pragma once

#include <Arduino.h>
#include <RadioLib.h>

extern CC1101 radio;

// Initialize the SPI bus and CC1101 without enabling transmission.
int16_t initializeRadio();

// Configure and start raw asynchronous receive mode.
int16_t startRawReceive(float frequencyMHz, bool ook, float bandwidthKHz);

// Configure and start raw asynchronous OOK transmission. The caller drives
// PIN_CC1101_GDO0 and must return the radio to standby when finished.
int16_t startRawOokTransmit(float frequencyMHz);
