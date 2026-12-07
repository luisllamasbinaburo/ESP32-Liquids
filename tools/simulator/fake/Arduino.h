// Minimal Arduino API for the PC simulator: simulated time, so every run produces the same frames.
#pragma once

#define _USE_MATH_DEFINES
#include <cmath>
#include <math.h>
#include <cstdint>
#include <cstdio>

inline uint32_t g_simMillis = 0;

inline uint32_t millis() { return g_simMillis; }
inline void delay(uint32_t ms) { g_simMillis += ms; }
