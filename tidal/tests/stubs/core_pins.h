// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// For test_keys.cpp, in place of teensy_core's.
#pragma once
#include <stdint.h>
uint32_t millis();
uint8_t digitalRead(uint8_t pin);
void pinMode(uint8_t pin, uint8_t mode);
void attachInterrupt(uint8_t pin, void (*function)(void), int mode);
void detachInterrupt(uint8_t pin);
enum { INPUT_PULLUP, FALLING };
