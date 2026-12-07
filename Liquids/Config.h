// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// Everything that can be tuned. Large changes to the physics need new stability and memory checks
// (run the tests in tests/ and the simulator).
#pragma once
#include <stdint.h>

namespace liquidsconfig {

// ---- Image
constexpr int RenderWidth = 240;  // the tank image, scaled to fit other screens
constexpr int RenderHeight = 135;

// ---- Physics
constexpr int GridWidth = 58;  // velocity grid, including a one-cell wall all around
constexpr int GridHeight = 33;
constexpr int MaxParticles = 2100;    // the initial fill uses 2059
constexpr float InitialFill = 0.46f;     // fraction of the tank height
constexpr float ParticleRadius = 0.27f;  // minimum marker separation, in grid cells
constexpr int PressureIterations = 32;
constexpr float Gravity = 32.0f;         // grid cells / s^2 for 1 g
constexpr float MaxGravity = 3.0f;       // g; caps hard shakes
constexpr int SimulationHz = 60;         // fixed physics step
constexpr int MaxStepsPerUpdate = 4;     // if the CPU falls behind, slow down instead of stalling

// ---- Froth, bubbles and sparks
constexpr int MaxBubbles = 48;
constexpr float FrothBuoyancy = 0.8f;    // froth feels (1 - this) times gravity: lighter, it floats
constexpr float BubbleRise = 7.0f;       // grid cells / s, on top of the flow that carries them

// ---- Look
constexpr float FoamSpeedLow = 12.0f;    // grid cells / s where crests start to turn white
constexpr float FoamSpeedHigh = 30.0f;   // ... and where they are fully white

// ---- Sketch
constexpr uint32_t FrameIntervalMs = 25;  // display refresh limit (40 fps)
constexpr uint8_t Brightness = 180;
constexpr float TiltSmoothingMs = 120;    // low-pass filter that separates tilt from shakes
constexpr float ShakeGain = 2.5f;         // amplifies the fast part of the accelerometer
constexpr uint32_t HoldMs = 800;          // long press
constexpr uint32_t BannerMs = 1600;       // how long the liquid name stays on screen
// Display rotation 1 (landscape). Accelerometer -> screen gravity, tested on the M5StickC Plus.
constexpr float ImuXSign = -1.0f;  // screen gravity X = sign * accelerometer Y
constexpr float ImuYSign = -1.0f;  // screen gravity Y = sign * accelerometer X

}  // namespace liquidsconfig
