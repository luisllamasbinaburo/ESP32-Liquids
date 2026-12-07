// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// The liquids that button B cycles through. Each one has its own colours, viscosity, froth and bubbles.
#pragma once
#include "Tank.h"

namespace liquids {

constexpr Palette Themes[] = {
    // name       background top / bottom      glass
    //            deep            shallow          rim              highlight        foam             bubble
    //            absorption  flipRatio  foaminess  foamLife  head  bubbles  bubbleSize  effect
    {"WATER", {6, 10, 18}, {12, 20, 32}, {70, 96, 116},
     {4, 34, 96}, {36, 150, 220}, {120, 210, 255}, {255, 255, 255}, {226, 242, 255}, {200, 235, 255},
     0.11f, 0.95f, 0.0f, 1.0f, 0.0f, 0, 1.0f, Effect::Liquid},
    // Beer: a thick, long-lasting head that grows when you shake the glass
    {"BEER", {14, 10, 6}, {24, 18, 10}, {112, 100, 80},
     {150, 66, 0}, {252, 178, 30}, {255, 214, 110}, {255, 255, 240}, {252, 246, 228}, {255, 236, 170},
     0.09f, 0.94f, 1.4f, 25.0f, 2.2f, 40, 1.0f, Effect::Liquid},
    // Cola: very fizzy, the froth is brown and gone in a few seconds
    {"COLA", {10, 8, 8}, {20, 14, 12}, {100, 84, 76},
     {22, 5, 2}, {112, 38, 10}, {210, 110, 56}, {255, 240, 230}, {200, 152, 110}, {236, 200, 170},
     0.14f, 0.95f, 2.2f, 3.5f, 0.9f, 48, 0.9f, Effect::Liquid},
    // Lava: glows from inside, a dark crust forms on the surface and cracks; stirring melts it
    {"LAVA", {16, 6, 6}, {30, 10, 8}, {110, 70, 60},
     {236, 96, 6}, {150, 22, 0}, {255, 140, 20}, {255, 226, 110}, {34, 18, 16}, {255, 200, 80},
     0.16f, 0.72f, 0.0f, 0.8f, 0.0f, 16, 1.0f, Effect::Lava},
    // Slime: thick, with a few big slow bubbles
    {"SLIME", {8, 12, 8}, {14, 22, 12}, {84, 110, 80},
     {18, 92, 12}, {150, 255, 46}, {210, 255, 120}, {255, 255, 255}, {236, 255, 210}, {214, 255, 160},
     0.10f, 0.80f, 0.0f, 1.0f, 0.0f, 8, 2.4f, Effect::Liquid},
    {"MERCURY", {10, 10, 14}, {20, 20, 26}, {96, 96, 110},
     {58, 62, 74}, {200, 206, 218}, {255, 255, 255}, {255, 255, 255}, {245, 245, 250}, {255, 255, 255},
     0.08f, 0.97f, 0.0f, 1.0f, 0.0f, 0, 1.0f, Effect::Liquid},
};
constexpr int ThemeCount = sizeof(Themes) / sizeof(Themes[0]);

}  // namespace liquids
