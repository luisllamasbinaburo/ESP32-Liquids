// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// ESP32-Liquids: a tank of liquid on an M5StickC Plus. Tilt it, shake it, splash it.
//   Tilt      gravity follows the device; shaking moves the liquid like a real container
//   A         splash              hold A   refill the tank
//   B         next liquid         hold B   automatic rocking on / off
//   Power     frame rate and gravity overlay
#include <M5Unified.h>
#include <math.h>
#include "Tank.h"
#include "Themes.h"

using namespace liquidsconfig;

// On the ESP32 the physics runs in its own task on core 0, and the loop draws on core 1.
// The PC simulator has no threads and runs both in the loop.
#if defined(ARDUINO_ARCH_ESP32)
#define WATER_PHYSICS_TASK 1
#else
#define WATER_PHYSICS_TASK 0
#endif

liquids::Tank tank;
uint16_t frameBuffer[RenderWidth * RenderHeight];  // static: a 64 KB block is not always free on the heap
M5Canvas canvas(&M5.Display);

volatile float gravityX = 0, gravityY = 1;  // written by the loop, read by the physics
float tiltX = 0, tiltY = 1;                 // slow part of the accelerometer

int theme = 0;
bool demoMode = false, showStats = false, fitsScreen = false;
uint32_t previousMs = 0, demoMs = 0, splashCount = 0;
const char* bannerText = nullptr;
uint32_t bannerUntil = 0;

uint32_t statsStartMs = 0, statsStartSteps = 0, statsFrames = 0;
float fps = 0, simulationSpeed = 0;

#if WATER_PHYSICS_TASK
SemaphoreHandle_t tankMutex;
// Keeps the physics task away from the tank while the loop reads or changes it
struct TankLock {
    TankLock() { xSemaphoreTake(tankMutex, portMAX_DELAY); }
    ~TankLock() { xSemaphoreGive(tankMutex); }
};

void physicsTask(void*) {
    constexpr uint32_t PeriodMs = 1000 / SimulationHz;
    uint32_t previous = millis();
    for (;;) {
        const uint32_t started = millis();
        {
            TankLock lock;
            tank.advance(started - previous, gravityX, gravityY);
        }
        previous = started;
        // Always wait at least one tick, so the core 0 idle task (and its watchdog) can run
        const uint32_t spent = millis() - started;
        vTaskDelay(pdMS_TO_TICKS(spent + 1 < PeriodMs ? PeriodMs - spent : 1));
    }
}
#else
struct TankLock {
    TankLock() {}
};
#endif

void showBanner(const char* text) {
    bannerText = text;
    bannerUntil = millis() + BannerMs;
}

void selectTheme(int index) {
    theme = index % liquids::ThemeCount;
    {
        TankLock lock;
        tank.setLiquid(liquids::Themes[theme]);
    }
    showBanner(liquids::Themes[theme].name);
}

void readButtons() {
    if (M5.BtnA.wasPressed()) {
        // Alternate the splash between the left, the right and the middle of the tank
        static const float Spots[] = {0.3f, 0.72f, 0.5f};
        TankLock lock;
        tank.splash(Spots[splashCount++ % 3]);
    }
    if (M5.BtnA.wasHold()) {
        TankLock lock;
        tank.reset();
    }
    if (M5.BtnB.wasClicked()) selectTheme(theme + 1);
    if (M5.BtnB.wasHold()) {
        demoMode = !demoMode;
        showBanner(demoMode ? "AUTO" : "TILT");
    }
    if (M5.BtnPWR.wasClicked()) showStats = !showStats;
}

void readGravity(uint32_t elapsedMs) {
    float gx, gy;
    if (demoMode) {
        demoMs = (demoMs + elapsedMs) % 9600;
        liquids::demoGravity(demoMs * 0.001f, gx, gy);
    } else {
        float ax, ay, az;
        if (!M5.Imu.getAccel(&ax, &ay, &az)) return;
        // The accelerometer measures gravity minus the device's own acceleration, which is exactly
        // the gravity the liquid feels inside a moving container. Its slow part is the tilt; the
        // fast part (shakes, bumps) is amplified, because a 2 cm screen barely moves.
        const float rawX = ImuXSign * ay, rawY = ImuYSign * ax;
        const float blend = 1 - expf(-float(elapsedMs) / TiltSmoothingMs);
        tiltX += (rawX - tiltX) * blend;
        tiltY += (rawY - tiltY) * blend;
        gx = tiltX + (rawX - tiltX) * ShakeGain;
        gy = tiltY + (rawY - tiltY) * ShakeGain;
    }
    gravityX = gx;
    gravityY = gy;
}

void drawText(const char* text, int x, int y, int size, uint16_t color) {
    canvas.setTextSize(size);
    canvas.setTextColor(TFT_BLACK);
    canvas.drawString(text, x + 1, y + 1);
    canvas.setTextColor(color);
    canvas.drawString(text, x, y);
}

void drawOverlays(uint32_t now) {
    canvas.setTextDatum(textdatum_t::middle_center);
    if (bannerText && int32_t(bannerUntil - now) > 0) drawText(bannerText, RenderWidth / 2, 26, 2, TFT_WHITE);
    if (showStats) {
        char line[24];
        canvas.setTextDatum(textdatum_t::top_left);
        snprintf(line, sizeof(line), "%.0f fps", fps);
        drawText(line, 12, 9, 1, TFT_WHITE);
        snprintf(line, sizeof(line), "sim %.0f%%", simulationSpeed);
        drawText(line, 12, 19, 1, TFT_WHITE);
        // Gravity arrow: should always point to the floor
        const int cx = RenderWidth - 26, cy = 24;
        canvas.fillCircle(cx, cy, 2, TFT_WHITE);
        canvas.drawLine(cx, cy, cx + int(gravityX * 14), cy + int(gravityY * 14), TFT_YELLOW);
    }
}

void drawFrame(uint32_t now) {
    {
        TankLock lock;
        tank.capture();
    }
    // The sprite stores RGB565 big-endian, hence the byte swap
    tank.render(frameBuffer, RenderWidth * RenderHeight, liquids::Themes[theme], true);
    drawOverlays(now);
    if (fitsScreen) {
        canvas.pushSprite(0, 0);
    } else {
        const float sx = float(M5.Display.width()) / RenderWidth, sy = float(M5.Display.height()) / RenderHeight;
        const float scale = sx < sy ? sx : sy;
        canvas.pushRotateZoom(&M5.Display, M5.Display.width() * 0.5f, M5.Display.height() * 0.5f, 0, scale, scale);
    }
}

void updateStats(uint32_t now) {
    ++statsFrames;
    if (now - statsStartMs < 1000) return;
    const uint32_t steps = tank.stepCount();
    fps = statsFrames * 1000.0f / (now - statsStartMs);
    simulationSpeed = (steps - statsStartSteps) * 100000.0f / (float(SimulationHz) * (now - statsStartMs));
    statsStartMs = now;
    statsStartSteps = steps;
    statsFrames = 0;
}

void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);
#if WATER_PHYSICS_TASK
    tankMutex = xSemaphoreCreateMutex();
#endif
    M5.Display.setRotation(1);
    M5.Display.setBrightness(Brightness);
    M5.Display.fillScreen(TFT_BLACK);
    M5.BtnA.setHoldThresh(HoldMs);
    M5.BtnB.setHoldThresh(HoldMs);

    canvas.setColorDepth(16);
    canvas.setBuffer(frameBuffer, RenderWidth, RenderHeight, 16);
    fitsScreen = M5.Display.width() == RenderWidth && M5.Display.height() == RenderHeight;

    if (!tank.begin()) {
        M5.Display.setTextColor(TFT_WHITE);
        M5.Display.drawString("Liquids: not enough RAM", 4, 4);
        for (;;) delay(1000);
    }
    demoMode = !M5.Imu.isEnabled();  // without an IMU, rock the tank automatically
    selectTheme(0);

#if WATER_PHYSICS_TASK
    xTaskCreatePinnedToCore(physicsTask, "physics", 6144, nullptr, 1, nullptr, 0);
#endif
    previousMs = statsStartMs = millis();
}

void loop() {
    M5.update();
    const uint32_t now = millis();
    const uint32_t elapsed = now - previousMs;
    previousMs = now;

    readButtons();
    readGravity(elapsed);
#if !WATER_PHYSICS_TASK
    tank.advance(elapsed, gravityX, gravityY);
#endif
    drawFrame(now);
    updateStats(now);

    const uint32_t spent = millis() - now;
    if (spent < FrameIntervalMs) delay(FrameIntervalMs - spent);
}
