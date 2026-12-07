// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// 2D PIC/FLIP liquid in a sealed glass tank, plus a renderer that draws it as one continuous body.
// No Arduino or M5 dependencies: the same file runs on the ESP32 and in the PC simulator.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "Config.h"

namespace liquids {

struct Rgb {
    uint8_t r, g, b;
};

enum class Effect : uint8_t {
    Liquid,  // foam = froth on top, bubbles rise through the liquid
    Lava,    // foam = dark crust that forms where the lava meets the air, bubbles = sparks
};

// Colours and behaviour of one liquid (see Themes.h)
struct Palette {
    const char* name;
    Rgb backgroundTop, backgroundBottom;  // behind the tank
    Rgb glass;                            // tank outline and scale marks
    Rgb deep, shallow;                    // body colour far from / close to the surface
    Rgb rim;                              // thin bright band along the surface (lava: glowing cracks)
    Rgb highlight;                        // reflection of a light at the top left (lava: hot veins)
    Rgb foam;                             // froth and fast crests (lava: crust)
    Rgb bubble;                           // rising bubbles (lava: sparks)
    float absorption;                     // how fast "shallow" turns into "deep" with depth
    float flipRatio;                      // 0..1, lower values make a thicker, more viscous liquid
    float foaminess;                      // froth made by fast motion, per second; 0 = never froths
    float foamLife;                       // seconds for froth to turn back into liquid (lava: to form crust)
    float head;                           // layer of froth on top after a reset, in grid cells
    uint8_t bubbles;                      // rising bubbles or sparks, up to liquidsconfig::MaxBubbles
    float bubbleSize;                     // bubble radius, in pixels
    Effect effect;
};

// Summary of the particle state, for tests and the simulator
struct Stats {
    int particles = 0;
    float centerX = 0, centerY = 0;
    float maximumSpeed = 0;
    float meanDivergence = 0;
    bool finite = true;
};

class Tank {
public:
    Tank() = default;
    ~Tank();
    Tank(const Tank&) = delete;
    Tank& operator=(const Tank&) = delete;

    bool begin();  // allocates everything; false if there is not enough RAM
    void reset();  // initial fill, at rest

    // Runs the fixed-step simulation for elapsedMs. Gravity is in g, in screen axes (+X right,
    // +Y down). It may include the device's own acceleration: that is what makes shaking work.
    void advance(uint32_t elapsedMs, float gravityX, float gravityY);
    void splash(float position);  // upward jet; position 0 = left wall, 1 = right wall
    void setLiquid(const Palette& palette);  // viscosity, froth, bubbles; refills the froth head

    // Drawing is split in two so the physics can run on the other core: capture() reads the
    // particles (call it while the physics is paused), render() only uses what capture() stored.
    void capture();
    bool render(uint16_t* pixels, size_t count, const Palette& palette, bool swapBytes = false);

    Stats stats() const;
    size_t memoryBytes() const;
    uint32_t stepCount() const;  // simulation steps run since begin()
    // Position of one marker, in grid cells (1 .. GridWidth - 1). Only for diagnostic images.
    bool marker(int index, float& x, float& y) const;

private:
    struct Data;
    Data* d_ = nullptr;
    void step(float gx, float gy);
    void buildBuckets();
    void separate();
    void collide();
    void transferToGrid();
    void project();
    void transferToParticles();
    void buildSurface();
    void updateMarks();
    void updateBubbles(float gx, float gy);
    void respawnBubble(int index);
    void applyHead();
    void shadeRow(int row, const Palette& palette);
    void drawBubbles(uint16_t* pixels, const Palette& palette, bool swapBytes) const;
};

// Repeatable rocking motion, used by the demo mode and the simulator
void demoGravity(float seconds, float& gx, float& gy);

}  // namespace liquids
