// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// For test_keys_imx.cpp, in place of the chip maker's.
#pragma once
#include <stdint.h>
enum { GPIO2 = 2 };
uint32_t GPIO_PinRead(int port, uint32_t pin);
uint32_t GPIO_GetPinsInterruptFlags(int port);
void GPIO_ClearPinsInterruptFlags(int port, uint32_t mask);
