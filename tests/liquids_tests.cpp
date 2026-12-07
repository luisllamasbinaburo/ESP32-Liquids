// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// Physics and renderer checks, run on the PC with CTest (see the README).
#include "Themes.h"
#include "Tank.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

static void require(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

int main() {
    using namespace liquidsconfig;
    constexpr size_t Count = RenderWidth * RenderHeight;
    const liquids::Palette& palette = liquids::Themes[0];
    // One guard word before and after the image, to catch writes out of bounds
    std::vector<uint16_t> guarded(Count + 2, 0xBEEF);

    liquids::Tank tank;
    require(!tank.render(guarded.data() + 1, Count, palette), "render before begin() must fail");
    require(tank.begin(), "allocation");
    require(!tank.render(nullptr, Count, palette) && !tank.render(guarded.data() + 1, Count - 1, palette), "buffer validation");
    const int particles = tank.stats().particles;
    require(particles > 1500 && particles < MaxParticles, "initial marker count");

    for (int i = 0; i < 250; ++i) tank.advance(40, 0, 1);
    const auto rest = tank.stats();
    require(rest.finite && rest.particles == particles, "settling: stable and no markers lost");
    require(rest.maximumSpeed < 8, "resting water must not keep spraying");
    require(rest.centerY > GridHeight * 0.65f, "gravity must pool the water at the bottom");
    require(rest.meanDivergence < 0.5f, "pressure projection residual");

    for (int i = 0; i < 150; ++i) tank.advance(40, 0.85f, 0.53f);
    const auto tilted = tank.stats();
    require(tilted.finite && tilted.centerX > rest.centerX + 5, "tilt must move the water to the right");

    tank.splash(0.3f);
    tank.splash(0.9f);
    for (int i = 0; i < 100; ++i) tank.advance(40, -1.5f, -0.5f);
    require(tank.stats().finite && tank.stats().particles == particles, "splash and upside down");

    // Hard shaking, as the sketch feeds it: big, fast changes of the gravity vector
    for (int i = 0; i < 120; ++i) tank.advance(25, (i / 3) % 2 ? 3.0f : -3.0f, 1);
    require(tank.stats().finite && tank.stats().particles == particles, "shaking");

    // Froth: a beer head floats on top, and shaking makes more of it
    tank.setLiquid(liquids::Themes[1]);
    for (int i = 0; i < 100; ++i) tank.advance(40, 0, 1);
    require(tank.stats().finite && tank.stats().particles == particles, "froth and bubbles stay stable");

    // Every liquid, including the viscous ones
    for (int k = 0; k < liquids::ThemeCount; ++k) {
        tank.setLiquid(liquids::Themes[k]);
        for (int i = 0; i < 40; ++i) tank.advance(40, 0.6f, 0.8f);
        tank.capture();
        require(tank.render(guarded.data() + 1, Count, liquids::Themes[k]), "render every liquid");
        require(tank.stats().finite, "every liquid stays stable");
    }
    liquids::Palette broken = liquids::Themes[1];
    broken.flipRatio = broken.foamLife = std::numeric_limits<float>::quiet_NaN();
    broken.bubbles = 255;
    tank.setLiquid(broken);
    for (int i = 0; i < 20; ++i) tank.advance(40, 0, 1);
    require(tank.stats().finite, "invalid liquid settings are ignored");
    tank.setLiquid(palette);

    // A long pause must not freeze the device catching up, and bad input must be ignored
    const uint32_t before = tank.stepCount();
    tank.advance(100000, 2.5f, 2.5f);
    require(tank.stepCount() - before <= uint32_t(MaxStepsPerUpdate), "catch-up is bounded");
    tank.advance(40, std::numeric_limits<float>::quiet_NaN(), 1);
    require(tank.stats().finite, "pause and invalid gravity handling");

    tank.capture();
    require(tank.render(guarded.data() + 1, Count, palette, true), "render with swapped bytes");
    require(guarded.front() == 0xBEEF && guarded.back() == 0xBEEF, "framebuffer bounds");

    tank.reset();
    require(tank.stats().particles == particles && tank.stats().maximumSpeed == 0, "reset");

    // Same fixed-step schedule -> same result at different display rates
    liquids::Tank a, b;
    require(a.begin() && b.begin(), "second allocation");
    for (int i = 0; i < 100; ++i) a.advance(20, 0.3f, 0.95f);
    for (int i = 0; i < 50; ++i) b.advance(40, 0.3f, 0.95f);
    require(a.stats().centerX == b.stats().centerX && a.stats().centerY == b.stats().centerY, "frame-rate independence");

    std::cout << particles << " markers, " << tank.memoryBytes() << " bytes; rest divergence " << rest.meanDivergence
              << "; gravity, tilt, splash, shake, liquids, bounds and fixed timestep: passed\n";
    return 0;
}
