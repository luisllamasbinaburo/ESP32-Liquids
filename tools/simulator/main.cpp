// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// PC simulator for the Liquids sketch.
//
// Compiles the real sketch (Liquids.ino + Tank.cpp) against fake Arduino / M5Unified headers,
// drives the simulated accelerometer and buttons with a script, and records the screen inside
// a drawn M5StickC Plus body (landscape):
//   <frames>/demo-NNN.png    frames of demo.gif: water tilted, turned over, shaken and splashed
//   <frames>/liquids-NNN.png frames of liquids.gif: beer and cola shaken until they froth, lava
//   <images>/liquids.png     every liquid
//   <images>/markers.png     what the physics simulates vs what the screen shows
//
// Usage: liquids_sim <frames folder> <images folder>

#include "Arduino.h"
#include "M5Unified.h"
#include "../../Liquids/Liquids.ino"

#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

// ---------------------------------------------------------------- device frame

static constexpr int SCREEN_W = SimDisplay::PANEL_H, SCREEN_H = SimDisplay::PANEL_W;  // landscape
static constexpr int PAD_LEFT = 16, PAD_RIGHT = 54, PAD_Y = 14, BEZEL = 5;
static constexpr int IMG_W = SCREEN_W + PAD_LEFT + PAD_RIGHT, IMG_H = SCREEN_H + 2 * PAD_Y;
static constexpr int SCALE = 2;

static constexpr uint32_t TRANSPARENT_KEY = 0x01000000;  // not a real RGB888 colour
static constexpr uint32_t BODY = 0xFF6A13, BODY_EDGE = 0xC4500C, BEZEL_COLOR = 0x0A0A0C, BUTTON = 0x2A2A30, BUTTON_DOWN = 0x6A6A74;

using Image = std::vector<uint32_t>;

static bool InRoundRect(int x, int y, int x0, int y0, int w, int h, int r) {
    if (x < x0 || y < y0 || x >= x0 + w || y >= y0 + h) return false;
    const int cx = x < x0 + r ? x0 + r : (x >= x0 + w - r ? x0 + w - r - 1 : x);
    const int cy = y < y0 + r ? y0 + r : (y >= y0 + h - r ? y0 + h - r - 1 : y);
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

static uint32_t Rgb888(uint16_t c) {
    const uint32_t r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    return (r << 16) | (g << 8) | b;
}

// Screen contents inside a stick-shaped body (no logos, just the shape). Button A is on the right
// in this orientation; it lights up while pressed.
static Image ComposeFrame() {
    Image img(IMG_W * IMG_H, TRANSPARENT_KEY);
    const int buttonW = 18, buttonH = 46;
    const int buttonX = PAD_LEFT + SCREEN_W + BEZEL + 14, buttonY = (IMG_H - buttonH) / 2;
    for (int y = 0; y < IMG_H; y++) {
        for (int x = 0; x < IMG_W; x++) {
            uint32_t c = TRANSPARENT_KEY;
            if (InRoundRect(x, y, 0, 0, IMG_W, IMG_H, 18)) c = BODY_EDGE;
            if (InRoundRect(x, y, 2, 2, IMG_W - 4, IMG_H - 4, 16)) c = BODY;
            if (InRoundRect(x, y, PAD_LEFT - BEZEL, PAD_Y - BEZEL, SCREEN_W + 2 * BEZEL, SCREEN_H + 2 * BEZEL, 4)) c = BEZEL_COLOR;
            if (InRoundRect(x, y, buttonX, buttonY, buttonW, buttonH, 6)) c = M5.BtnA.isPressed() ? BUTTON_DOWN : BUTTON;
            img[y * IMG_W + x] = c;
        }
    }
    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < SCREEN_W; x++) img[(y + PAD_Y) * IMG_W + x + PAD_LEFT] = Rgb888(M5.Display.readPixel(x, y));
    }
    return img;
}

// Several frames in a grid, with transparent gaps
static Image Grid(const std::vector<Image>& frames, int columns, int gap, int& w, int& h) {
    const int n = (int)frames.size(), rows = (n + columns - 1) / columns;
    w = columns * IMG_W + (columns - 1) * gap;
    h = rows * IMG_H + (rows - 1) * gap;
    Image img(size_t(w) * h, TRANSPARENT_KEY);
    for (int i = 0; i < n; i++) {
        // Centre an incomplete last row
        const int inRow = std::min(columns, n - (i / columns) * columns);
        const int x0 = (i % columns) * (IMG_W + gap) + (columns - inRow) * (IMG_W + gap) / 2, y0 = (i / columns) * (IMG_H + gap);
        for (int y = 0; y < IMG_H; y++)
            for (int x = 0; x < IMG_W; x++) img[size_t(y0 + y) * w + x0 + x] = frames[i][y * IMG_W + x];
    }
    return img;
}

// ---------------------------------------------------------------- PNG (stored deflate, no zlib needed)

static uint32_t Crc32(const uint8_t* data, size_t len, uint32_t crc = 0) {
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static void WritePng(const std::string& path, const Image& img, int imgW, int imgH, int scale = SCALE) {
    const int w = imgW * scale, h = imgH * scale;
    std::vector<uint8_t> raw;
    raw.reserve(size_t(h) * (w * 4 + 1));
    for (int y = 0; y < h; y++) {
        raw.push_back(0);  // filter: none
        for (int x = 0; x < w; x++) {
            const uint32_t c = img[size_t(y / scale) * imgW + x / scale];
            const bool clear = c == TRANSPARENT_KEY;
            raw.push_back(clear ? 0 : (c >> 16) & 255);
            raw.push_back(clear ? 0 : (c >> 8) & 255);
            raw.push_back(clear ? 0 : c & 255);
            raw.push_back(clear ? 0 : 255);
        }
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    for (size_t pos = 0; pos < raw.size(); pos += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - pos);
        z.push_back(pos + n == raw.size() ? 1 : 0);
        z.push_back(uint8_t(n & 255));
        z.push_back(uint8_t(n >> 8));
        z.push_back(uint8_t(~n & 255));
        z.push_back(uint8_t((~n >> 8) & 255));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    }
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    const uint32_t adler = (b << 16) | a;
    for (int i = 3; i >= 0; i--) z.push_back((adler >> (i * 8)) & 255);

    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { printf("Cannot write %s\n", path.c_str()); exit(1); }
    auto be32 = [&](uint32_t v) { uint8_t t[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; fwrite(t, 1, 4, f); };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        be32((uint32_t)data.size());
        std::vector<uint8_t> td(type, type + 4);
        td.insert(td.end(), data.begin(), data.end());
        fwrite(td.data(), 1, td.size(), f);
        be32(Crc32(td.data(), td.size()));
    };
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    const std::vector<uint8_t> ihdr = {uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w),
                                       uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 6, 0, 0, 0};
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    fclose(f);
}

// ---------------------------------------------------------------- script

static constexpr float PI_F = 3.14159265f;

// Sets what the accelerometer reads so the sketch sees this gravity, in screen axes
static void SetAccelerometer(float gx, float gy) {
    M5.Imu.ay = gx / ImuXSign;
    M5.Imu.ax = gy / ImuYSign;
    M5.Imu.az = 0;
}

using Motion = std::function<void(float t, float& gx, float& gy)>;

static void Upright(float, float& gx, float& gy) { gx = 0; gy = 1; }
static void Rocking(float t, float& gx, float& gy) {
    gx = 0.78f * sinf(2 * PI_F * t / 2.4f);
    gy = sqrtf(1 - gx * gx);
}
// One full turn of the device in its own plane, easing in and out
static Motion Turn(float seconds) {
    return [seconds](float t, float& gx, float& gy) {
        const float u = std::min(t / seconds, 1.0f);
        const float angle = 2 * PI_F * u * u * (3 - 2 * u);
        gx = sinf(angle);
        gy = cosf(angle);
    };
}
// Shaking side to side: the device's own acceleration adds to gravity
static void Shake(float t, float& gx, float& gy) {
    gx = 0.85f * sinf(2 * PI_F * 4.5f * t) * std::min(1.0f, t * 4);
    gy = 1;
}

static std::vector<Image> recording;
static bool recordOn = false;
static int loopCount = 0;

// Runs the sketch for `ms` with the given motion. Button presses last one loop.
static void Run(int ms, const Motion& motion, bool pressA = false, bool pressB = false) {
    const int loops = ms / int(FrameIntervalMs);
    for (int i = 0; i < loops; i++) {
        float gx, gy;
        motion(i * FrameIntervalMs * 0.001f, gx, gy);
        SetAccelerometer(gx, gy);
        M5.BtnA.down = pressA && i < 3;
        M5.BtnB.down = pressB && i == 0;
        loop();
        // The sketch draws at 40 fps; the GIF keeps every other frame (20 fps)
        if (recordOn && loopCount++ % 2 == 0) recording.push_back(ComposeFrame());
    }
    M5.BtnA.down = M5.BtnB.down = false;
}

// Writes the recorded frames as <prefix>NNN.png and starts a new recording
static void SaveRecording(const std::string& prefix) {
    for (size_t i = 0; i < recording.size(); i++) {
        char name[16];
        snprintf(name, sizeof(name), "%03zu.png", i);
        WritePng(prefix + name, recording[i], IMG_W, IMG_H, 1);
    }
    printf("Wrote %zu frames to %s*.png\n", recording.size(), prefix.c_str());
    recording.clear();
    recordOn = false;
    loopCount = 0;
}

// Draws the current state again without moving the simulation
static void Redraw(int themeIndex) {
    theme = themeIndex;
    bannerUntil = millis();
    drawFrame(millis());
}

int main(int argc, char** argv) {
    std::string frames = argc > 1 ? argv[1] : "frames", images = argc > 2 ? argv[2] : ".";
    for (std::string* s : {&frames, &images})
        if (!s->empty() && s->back() != '/' && s->back() != '\\') *s += '/';

    SetAccelerometer(0, 1);
    setup();
    Run(3000, Upright);  // settle, and let the first banner go

    // ---- demo.gif: water, tilted, turned over, shaken and splashed
    recordOn = true;
    Run(2400, Rocking);
    Run(3200, Turn(3.0f));
    Run(500, Upright);
    Run(1600, Shake);
    Run(300, Upright, true);  // splash
    Run(1200, Upright);
    SaveRecording(frames + "demo-");
    if (!tank.stats().finite) { printf("Non-finite or out-of-bounds fluid state\n"); return 2; }

    // ---- liquids.gif: shaken beer, fizzy cola, lava
    Run(2500, Upright);
    Run(1500, Upright, false, true);  // -> beer, with its head
    recordOn = true;
    Run(1000, Upright);
    Run(1500, Shake);
    Run(1500, Upright);
    Run(1000, Upright, false, true);  // -> cola
    Run(1300, Shake);
    Run(1700, Upright);
    Run(2400, Rocking, false, true);  // -> lava
    SaveRecording(frames + "liquids-");
    if (!tank.stats().finite) { printf("Non-finite or out-of-bounds fluid state\n"); return 2; }

    // ---- liquids.png: every liquid, a moment after a gentle rock
    std::vector<Image> liquids;
    for (int k = 0; k < liquids::ThemeCount; k++) {
        selectTheme(k);
        Run(2500, Upright);
        Run(1150, Rocking);
        Redraw(k);
        liquids.push_back(ComposeFrame());
    }
    int w, h;
    Image grid = Grid(liquids, 3, 16, w, h);
    WritePng(images + "liquids.png", grid, w, h, 1);
    printf("Wrote liquids.png\n");

    selectTheme(0);
    Run(2500, Upright);
    Run(1150, Rocking);
    // ---- markers.png: the particles the physics moves, next to the image drawn from them
    Redraw(0);
    const Image rendered = ComposeFrame();
    M5.Display.fillScreen(0x0841);
    float x, y;
    for (int i = 0; tank.marker(i, x, y); i++) {
        const int px = int(7 + (x - 1) / (GridWidth - 2) * (RenderWidth - 15));
        const int py = int(5 + (y - 1) / (GridHeight - 2) * (RenderHeight - 11));
        M5.Display.drawPixel(px, py, 0x5DDF);
    }
    const Image markers = ComposeFrame();
    grid = Grid({markers, rendered}, 2, 16, w, h);
    WritePng(images + "markers.png", grid, w, h, 1);
    printf("Wrote markers.png (%d markers, %zu bytes of tank memory)\n", tank.stats().particles, tank.memoryBytes());
    return 0;
}
