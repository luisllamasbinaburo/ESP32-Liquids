// Just enough of M5Unified / M5GFX to run the Liquids sketch on a PC.
// The display is an RGB565 framebuffer the size of an M5StickC Plus screen.
#pragma once

#include "Arduino.h"
#include "glcdfont.h"
#include <algorithm>
#include <cstring>
#include <vector>

enum : uint16_t { TFT_BLACK = 0x0000, TFT_WHITE = 0xFFFF, TFT_YELLOW = 0xFFE0 };

enum class textdatum_t : uint8_t {
    top_left = 0, top_center = 1, top_right = 2,
    middle_left = 4, middle_center = 5, middle_right = 6,
    bottom_left = 8, bottom_center = 9, bottom_right = 10,
};

// Drawing on a 16-bit buffer. Like M5GFX sprites, a canvas may store its pixels byte-swapped.
class SimGfx {
public:
    int32_t width() const { return _w; }
    int32_t height() const { return _h; }

    void drawPixel(int32_t x, int32_t y, uint16_t c) {
        if (x >= 0 && y >= 0 && x < _w && y < _h) _px[y * _w + x] = _swapped ? Swap(c) : c;
    }
    uint16_t readPixel(int32_t x, int32_t y) const {
        if (x < 0 || y < 0 || x >= _w || y >= _h) return 0;
        const uint16_t c = _px[y * _w + x];
        return _swapped ? Swap(c) : c;
    }
    void fillScreen(uint16_t c) { fillRect(0, 0, _w, _h, c); }
    void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) {
        for (int32_t j = y; j < y + h; j++)
            for (int32_t i = x; i < x + w; i++) drawPixel(i, j, c);
    }
    void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) {
        int32_t dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int32_t dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int32_t err = dx + dy;
        for (;;) {
            drawPixel(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int32_t e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
    void fillCircle(int32_t x0, int32_t y0, int32_t r, uint16_t c) {
        for (int32_t y = -r; y <= r; y++)
            for (int32_t x = -r; x <= r; x++)
                if (x * x + y * y <= r * r + r) drawPixel(x0 + x, y0 + y, c);
    }

    // Text with the classic 5x7 font (6x8 cell), transparent background
    void setTextSize(float s) { _textSize = (int)s; }
    void setTextColor(uint16_t c) { _textColor = c; }
    void setTextDatum(textdatum_t d) { _datum = d; }
    void drawString(const char* s, int32_t x, int32_t y) {
        const int32_t w = (int32_t)strlen(s) * 6 * _textSize, h = 8 * _textSize;
        const int d = (int)_datum;
        if ((d & 3) == 1) x -= w / 2; else if ((d & 3) == 2) x -= w;
        if ((d & 12) == 4) y -= h / 2; else if ((d & 12) == 8) y -= h;
        for (; *s; s++, x += 6 * _textSize) {
            const unsigned char* glyph = &glcdfont[(unsigned char)*s * 5];
            for (int i = 0; i < 5; i++)
                for (int j = 0; j < 8; j++)
                    if (glyph[i] & (1 << j)) fillRect(x + i * _textSize, y + j * _textSize, _textSize, _textSize, _textColor);
        }
    }

protected:
    uint16_t* _px = nullptr;
    int32_t _w = 0, _h = 0;
    bool _swapped = false;
    int _textSize = 1;
    uint16_t _textColor = 0xFFFF;
    textdatum_t _datum = textdatum_t::top_left;

    static uint16_t Swap(uint16_t c) { return uint16_t(c >> 8 | c << 8); }
};

class SimDisplay : public SimGfx {
public:
    static constexpr int PANEL_W = 135, PANEL_H = 240;  // M5StickC Plus
    void setRotation(uint8_t r) {
        _w = (r & 1) ? PANEL_H : PANEL_W;
        _h = (r & 1) ? PANEL_W : PANEL_H;
        _pixels.assign(size_t(_w) * _h, 0);
        _px = _pixels.data();
    }
    void setBrightness(uint8_t) {}

private:
    std::vector<uint16_t> _pixels;
};

// M5Canvas on a buffer owned by the sketch. 16-bit sprites keep their pixels byte-swapped.
class M5Canvas : public SimGfx {
public:
    explicit M5Canvas(SimDisplay* parent) : _parent(parent) {}
    void setColorDepth(int) {}
    void setBuffer(void* buffer, int32_t w, int32_t h, uint8_t) {
        _px = static_cast<uint16_t*>(buffer);
        _w = w;
        _h = h;
        _swapped = true;
    }
    void pushSprite(int32_t x, int32_t y) {
        for (int32_t j = 0; j < _h; j++)
            for (int32_t i = 0; i < _w; i++) _parent->drawPixel(x + i, y + j, readPixel(i, j));
    }
    void pushRotateZoom(SimDisplay* dst, float cx, float cy, float, float zx, float zy) {
        for (int32_t y = 0; y < dst->height(); y++)
            for (int32_t x = 0; x < dst->width(); x++) {
                const int32_t sx = int32_t((x - cx) / zx + _w * 0.5f), sy = int32_t((y - cy) / zy + _h * 0.5f);
                if (sx >= 0 && sy >= 0 && sx < _w && sy < _h) dst->drawPixel(x, y, readPixel(sx, sy));
            }
    }

private:
    SimDisplay* _parent;
};

// Buttons: main.cpp sets `down` before each loop(); update() turns it into M5Unified events
struct SimButton {
    bool down = false;
    void setHoldThresh(uint32_t ms) { _holdMs = ms; }
    bool wasPressed() const { return _pressed; }
    bool wasClicked() const { return _clicked; }
    bool wasHold() const { return _hold; }
    bool isPressed() const { return _isDown; }
    void update(uint32_t now) {
        _pressed = down && !_isDown;
        _clicked = !down && _isDown && !_held;
        if (_pressed) { _since = now; _held = false; }
        _hold = down && !_held && now - _since >= _holdMs;
        if (_hold) _held = true;
        _isDown = down;
    }

private:
    uint32_t _holdMs = 500, _since = 0;
    bool _isDown = false, _held = false, _pressed = false, _clicked = false, _hold = false;
};

struct SimImu {
    float ax = 0, ay = 0, az = 1;
    bool isEnabled() const { return true; }
    bool getAccel(float* x, float* y, float* z) { *x = ax; *y = ay; *z = az; return true; }
};

struct SimConfig {};

struct SimM5 {
    SimDisplay Display;
    SimImu Imu;
    SimButton BtnA, BtnB, BtnPWR;

    SimConfig config() { return {}; }
    void begin(SimConfig) { Display.setRotation(0); }
    void update() {
        for (SimButton* b : {&BtnA, &BtnB, &BtnPWR}) b->update(millis());
    }
};

inline SimM5 M5;
