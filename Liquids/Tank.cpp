// Copyright 2026 Luis Llamas. SPDX-License-Identifier: Apache-2.0
// Original PIC/FLIP implementation. Algorithm reference: Matthias Mueller,
// Ten Minute Physics, "How to write a FLIP Water Simulator" (2022).
#include "Tank.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace liquids {

// Colour while shading, before dithering to RGB565
struct Color {
    float r, g, b;
};

namespace {
using namespace liquidsconfig;

constexpr int NX = GridWidth, NY = GridHeight, Cells = NX * NY;
constexpr int SW = RenderWidth / 2 + 2, SH = RenderHeight / 2 + 2;  // surface field, ~2 px per sample
constexpr float Dt = 1.0f / SimulationHz;
constexpr float Spacing = 0.62f;                   // initial marker spacing, in grid cells
constexpr float MaxSpeed = 45;                     // grid cells / s
constexpr float MinDistance = ParticleRadius * 2;  // between marker centres
constexpr uint8_t FarFromAir = 255;                // depth of samples not yet reached
constexpr float MarkScale = 65535;                 // froth / crust amount: 0..1 stored in 16 bits
constexpr float SurfaceScale = 4096;               // surface density: fixed point, 16 bits
// Inner edge of the glass, in pixels
constexpr float GlassLeft = 7, GlassTop = 5, GlassRight = RenderWidth - 8, GlassBottom = RenderHeight - 6;
// Grid cells -> surface samples, and -> pixels
constexpr float ScaleX = float(SW - 3) / (NX - 2), ScaleY = float(SH - 3) / (NY - 2);
constexpr float PixelsX = (GlassRight - GlassLeft) / (NX - 2), PixelsY = (GlassBottom - GlassTop) / (NY - 2);

static_assert(MaxParticles < 32767, "Marker indices are 16 bit");
static_assert(Cells < 65536, "Cell indices are 16 bit");
static_assert(NX >= 8 && NY >= 8, "The fluid grid needs at least 8 cells on each axis");
static_assert(RenderWidth >= 32 && RenderHeight >= 32, "The renderer needs at least 32 pixels per axis");
static_assert(SimulationHz >= 20 && MaxStepsPerUpdate >= 1, "Invalid time step settings");
static_assert(MaxBubbles >= 0 && MaxBubbles <= 255, "Invalid bubble count");

enum Cell : uint8_t { Air, Fluid, Solid };

float clampf(float v, float a, float b) { return std::max(a, std::min(b, v)); }
float mix(float a, float b, float t) { return a + (b - a) * t; }
float smooth(float a, float b, float x) {
    const float t = clampf((x - a) / (b - a), 0, 1);
    return t * t * (3 - 2 * t);
}
int cell(int x, int y) { return y * NX + x; }
int cellOf(float x, float y) { return cell(int(clampf(x, 0, NX - 1.001f)), int(clampf(y, 0, NY - 1.001f))); }

// Bilinear weights of the four grid nodes around (x, y)
struct Weights {
    int at[4];
    float w[4];
};
Weights weights(float x, float y) {
    x = clampf(x, 0, NX - 1.001f);
    y = clampf(y, 0, NY - 1.001f);
    const int ix = int(x), iy = int(y);
    const float fx = x - ix, fy = y - iy;
    return {{cell(ix, iy), cell(ix + 1, iy), cell(ix, iy + 1), cell(ix + 1, iy + 1)},
            {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy}};
}
void deposit(float* field, const Weights& b, float value) {
    for (int k = 0; k < 4; ++k) field[b.at[k]] += b.w[k] * value;
}
float sample(const float* field, const Weights& b) {
    float sum = 0;
    for (int k = 0; k < 4; ++k) sum += b.w[k] * field[b.at[k]];
    return sum;
}

// Smooth pseudo-random noise in 0..1, for the lava textures
float hash(int x, int y) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
}
float valueNoise(float x, float y) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    float tx = x - fx, ty = y - fy;
    tx = tx * tx * (3 - 2 * tx);
    ty = ty * ty * (3 - 2 * ty);
    return mix(mix(hash(ix, iy), hash(ix + 1, iy), tx), mix(hash(ix, iy + 1), hash(ix + 1, iy + 1), tx), ty);
}

Color toColor(Rgb c) { return {float(c.r), float(c.g), float(c.b)}; }
Color mix(Color a, Color b, float t) { return {mix(a.r, b.r, t), mix(a.g, b.g, t), mix(a.b, b.b, t)}; }
Color add(Color a, Color b, float k) { return {a.r + b.r * k, a.g + b.g * k, a.b + b.b * k}; }
Color scale(Color a, float k) { return {a.r * k, a.g * k, a.b * k}; }

uint16_t rgb565(Color c, int x, int y) {
    // Ordered sub-LSB dither makes shallow RGB565 gradients less banded
    static const int8_t Bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const float q = (Bayer[y & 3][x & 3] - 7.5f) * 0.5f;
    const int r = int(clampf(c.r + q, 0, 255));
    const int g = int(clampf(c.g + q * 0.5f, 0, 255));
    const int b = int(clampf(c.b + q, 0, 255));
    return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}
Color fromRgb565(uint16_t c) {
    return {float((c >> 11) * 255 / 31), float(((c >> 5) & 63) * 255 / 63), float((c & 31) * 255 / 31)};
}
uint16_t swap16(uint16_t c) { return uint16_t(c >> 8 | c << 8); }
}  // namespace

struct Tank::Data {
    struct Particle {
        float x, y, vx, vy;
    };
    struct Bubble {
        float x, y, vx, vy, age;  // age < 0: waiting to appear
    };
    // Physics. Every allocation stays below 40 KB: the ESP32 heap is split in several regions.
    Particle* p = new (std::nothrow) Particle[MaxParticles];
    uint16_t* mark = new (std::nothrow) uint16_t[MaxParticles];  // froth or crust, 0..MarkScale
    float* u = new (std::nothrow) float[Cells];                  // staggered velocities
    float* v = new (std::nothrow) float[Cells];
    float* oldU = new (std::nothrow) float[Cells];
    float* oldV = new (std::nothrow) float[Cells];
    float* weightU = new (std::nothrow) float[Cells];
    float* weightV = new (std::nothrow) float[Cells];
    float* density = new (std::nothrow) float[Cells];
    uint8_t* type = new (std::nothrow) uint8_t[Cells];
    uint32_t* fluidCells = new (std::nothrow) uint32_t[Cells];   // cell index | open sides << 16
    int16_t* cellStart = new (std::nothrow) int16_t[Cells + 1];  // markers sorted by cell
    int16_t* order = new (std::nothrow) int16_t[MaxParticles];
    Bubble bubbles[MaxBubbles];
    // Rendering (written by capture(), read by render())
    uint16_t* surface = new (std::nothrow) uint16_t[SW * SH];    // smoothed marker density * SurfaceScale
    uint8_t* depth = new (std::nothrow) uint8_t[SW * SH];        // distance to the air, 3 per sample
    float* speed = new (std::nothrow) float[Cells];              // mean marker speed per cell
    float* froth = new (std::nothrow) float[Cells];              // mean froth / crust per cell
    uint8_t* hasMarkers = new (std::nothrow) uint8_t[Cells];     // 1 where the fields above are valid
    Color* rows = new (std::nothrow) Color[2 * SW];              // two shaded rows of the field
    Bubble shownBubbles[MaxBubbles];
    int rowIndex[2] = {-1, -1};
    float shownTime = 0;

    Palette liquid = {};
    int count = 0, fluidCount = 0;
    uint32_t accumulator = 0, steps = 0, seed = 0x2545F491u;
    float restDensity = 0, time = 0;
    float upX = 0, upY = -1;  // against gravity

    float random() {  // xorshift32, 0..1
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return float(seed & 0xFFFFFF) / float(0xFFFFFF);
    }
    bool valid() const {
        return p && mark && u && v && oldU && oldV && weightU && weightV && density && type && fluidCells && cellStart &&
               order && surface && depth && speed && froth && hasMarkers && rows;
    }
    ~Data() {
        delete[] p; delete[] mark; delete[] u; delete[] v; delete[] oldU; delete[] oldV; delete[] weightU;
        delete[] weightV; delete[] density; delete[] type; delete[] fluidCells; delete[] cellStart; delete[] order;
        delete[] surface; delete[] depth; delete[] speed; delete[] froth; delete[] hasMarkers; delete[] rows;
    }
    static size_t arraysBytes() {
        return (sizeof(Particle) + sizeof(uint16_t) + sizeof(int16_t)) * MaxParticles + 9 * sizeof(float) * Cells +
               2 * sizeof(uint8_t) * Cells + sizeof(uint32_t) * Cells + sizeof(int16_t) * (Cells + 1) +
               (sizeof(uint16_t) + sizeof(uint8_t)) * SW * SH + sizeof(Color) * 2 * SW;
    }
};

Tank::~Tank() { delete d_; }

bool Tank::begin() {
    if (!d_) d_ = new (std::nothrow) Data;
    if (!d_ || !d_->valid()) {
        delete d_;
        d_ = nullptr;
        return false;
    }
    d_->liquid.flipRatio = 0.95f;
    d_->liquid.foamLife = 1;
    reset();
    return true;
}

size_t Tank::memoryBytes() const { return d_ ? sizeof(Data) + Data::arraysBytes() : 0; }
uint32_t Tank::stepCount() const { return d_ ? d_->steps : 0; }

bool Tank::marker(int index, float& x, float& y) const {
    if (!d_ || index < 0 || index >= d_->count) return false;
    x = d_->p[index].x;
    y = d_->p[index].y;
    return true;
}

void Tank::setLiquid(const Palette& palette) {
    if (!d_) return;
    d_->liquid = palette;
    d_->liquid.flipRatio = std::isfinite(palette.flipRatio) ? clampf(palette.flipRatio, 0, 1) : 0.95f;
    d_->liquid.foamLife = std::isfinite(palette.foamLife) && palette.foamLife > 0.05f ? palette.foamLife : 0.05f;
    d_->liquid.bubbles = uint8_t(std::min(int(palette.bubbles), MaxBubbles));
    std::fill(d_->mark, d_->mark + MaxParticles, uint16_t(0));
    applyHead();
    for (int i = 0; i < MaxBubbles; ++i) {
        d_->bubbles[i] = {0, 0, 0, 0, 0};
        respawnBubble(i);
    }
}

void Tank::reset() {
    if (!d_) return;
    d_->count = 0;
    d_->accumulator = 0;
    d_->restDensity = 0;
    // Hexagonal packing from the floor up
    const float top = 1 + (NY - 2) * (1 - InitialFill);
    for (float y = top; y < NY - 1 - ParticleRadius && d_->count < MaxParticles; y += Spacing) {
        const int row = int((y - top) / Spacing + 0.5f);
        for (float x = 1 + ParticleRadius + (row & 1) * Spacing * 0.5f;
             x < NX - 1 - ParticleRadius && d_->count < MaxParticles; x += Spacing) {
            d_->p[d_->count++] = {x, y, 0, 0};
        }
    }
    // The density of the packed water is the reference that the pressure solve keeps
    transferToGrid();
    float total = 0;
    int n = 0;
    for (int y = int(top) + 2; y < NY - 3; ++y) {
        for (int x = 3; x < NX - 3; ++x) {
            total += d_->density[cell(x, y)];
            ++n;
        }
    }
    d_->restDensity = n ? total / n : 1;
    d_->upX = 0;
    d_->upY = -1;
    setLiquid(d_->liquid);
    buildSurface();
}

// A freshly poured drink has a head of froth: the markers highest up (against gravity) start as froth
void Tank::applyHead() {
    if (d_->liquid.effect != Effect::Liquid || d_->liquid.head <= 0 || d_->count == 0) return;
    const float filled = InitialFill * (NY - 2);
    const int k = std::min(d_->count, int(d_->count * d_->liquid.head / filled));
    if (k <= 0) return;
    for (int i = 0; i < d_->count; ++i) d_->order[i] = int16_t(i);
    const float ux = d_->upX, uy = d_->upY;
    const auto* p = d_->p;
    std::nth_element(d_->order, d_->order + (k - 1), d_->order + d_->count, [p, ux, uy](int16_t a, int16_t b) {
        return p[a].x * ux + p[a].y * uy > p[b].x * ux + p[b].y * uy;
    });
    for (int i = 0; i < k; ++i) d_->mark[d_->order[i]] = uint16_t(MarkScale);
}

void Tank::advance(uint32_t elapsedMs, float gx, float gy) {
    if (!d_ || !std::isfinite(gx) || !std::isfinite(gy)) return;
    gx = clampf(gx, -MaxGravity, MaxGravity);
    gy = clampf(gy, -MaxGravity, MaxGravity);
    // Fixed steps keep the result independent of the frame rate. If the CPU cannot keep up,
    // the backlog is dropped: the water moves in slow motion instead of stalling.
    d_->accumulator += std::min(elapsedMs, uint32_t(250)) * SimulationHz;
    for (int n = 0; d_->accumulator >= 1000 && n < MaxStepsPerUpdate; ++n) {
        step(gx * Gravity, gy * Gravity);
        d_->accumulator -= 1000;
        ++d_->steps;
    }
    d_->accumulator = std::min(d_->accumulator, uint32_t(999));
}

void Tank::splash(float position) {
    if (!d_) return;
    const float centre = 1 + clampf(position, 0, 1) * (NX - 2);
    for (int i = 0; i < d_->count; ++i) {
        auto& p = d_->p[i];
        const float dx = (p.x - centre) / (NX * 0.12f);
        const float jet = 1 / (1 + dx * dx * dx * dx);
        p.vy -= 17 * jet;
        p.vx += (centre < NX / 2 ? 4 : -4) * jet;  // lean towards the middle of the tank
    }
}

// ---- Physics

void Tank::step(float gx, float gy) {
    const float g = std::sqrt(gx * gx + gy * gy);
    if (g > 0.2f * Gravity) {
        d_->upX = -gx / g;
        d_->upY = -gy / g;
    }
    // Froth is lighter than the liquid: under the surface it feels less gravity, so the heavier
    // liquid around it sinks and it slowly floats up. Once there is air above it, it weighs
    // normally and rests on top.
    const bool frothy = d_->liquid.effect == Effect::Liquid && d_->liquid.foaminess > 0;
    for (int i = 0; i < d_->count; ++i) {
        auto& p = d_->p[i];
        float weight = 1;
        if (frothy && d_->mark[i] && d_->type[cellOf(p.x + d_->upX, p.y + d_->upY)] == Fluid)
            weight = 1 - FrothBuoyancy * d_->mark[i] / MarkScale;
        p.vx = clampf(p.vx + gx * weight * Dt, -MaxSpeed, MaxSpeed);
        p.vy = clampf(p.vy + gy * weight * Dt, -MaxSpeed, MaxSpeed);
        p.x += p.vx * Dt;
        p.y += p.vy * Dt;
    }
    collide();
    separate();
    collide();
    transferToGrid();
    project();
    transferToParticles();
    updateMarks();
    updateBubbles(gx, gy);
    d_->time += Dt;
}

// Counting sort of the markers by cell: the markers of cell c are order[cellStart[c] .. cellStart[c + 1])
void Tank::buildBuckets() {
    std::fill(d_->cellStart, d_->cellStart + Cells + 1, int16_t(0));
    for (int i = 0; i < d_->count; ++i) ++d_->cellStart[cellOf(d_->p[i].x, d_->p[i].y)];
    for (int c = 1; c < Cells; ++c) d_->cellStart[c] += d_->cellStart[c - 1];
    for (int i = d_->count - 1; i >= 0; --i) d_->order[--d_->cellStart[cellOf(d_->p[i].x, d_->p[i].y)]] = int16_t(i);
    d_->cellStart[Cells] = int16_t(d_->count);
}

// Pushes overlapping markers apart. Each pair is visited once: the cell itself and four of its
// eight neighbours (the other four see this cell as their neighbour).
void Tank::separate() {
    buildBuckets();
    const auto push = [this](int ia, int ib) {
        auto& a = d_->p[ia];
        auto& b = d_->p[ib];
        float dx = b.x - a.x, dy = b.y - a.y;
        float distance2 = dx * dx + dy * dy;
        if (distance2 >= MinDistance * MinDistance) return;
        if (distance2 < 0.000001f) {
            dx = 0.001f;
            dy = 0;
            distance2 = 0.000001f;
        }
        const float distance = std::sqrt(distance2);
        const float correction = 0.5f * (MinDistance - distance) / distance;
        dx *= correction;
        dy *= correction;
        a.x -= dx;
        a.y -= dy;
        b.x += dx;
        b.y += dy;
    };
    static const int Neighbours[4][2] = {{1, 0}, {-1, 1}, {0, 1}, {1, 1}};
    for (int y = 0; y < NY; ++y) {
        for (int x = 0; x < NX; ++x) {
            const int c = cell(x, y);
            const int begin = d_->cellStart[c], end = d_->cellStart[c + 1];
            if (begin == end) continue;
            for (int i = begin; i < end; ++i) {
                for (int j = i + 1; j < end; ++j) push(d_->order[i], d_->order[j]);
            }
            for (const auto& offset : Neighbours) {
                const int nx = x + offset[0], ny = y + offset[1];
                if (nx < 0 || nx >= NX || ny >= NY) continue;
                const int n = cell(nx, ny);
                for (int i = begin; i < end; ++i) {
                    for (int j = d_->cellStart[n]; j < d_->cellStart[n + 1]; ++j) push(d_->order[i], d_->order[j]);
                }
            }
        }
    }
}

// Sealed box: markers stay inside and lose the velocity that points into the wall
void Tank::collide() {
    constexpr float Low = 1 + ParticleRadius;
    constexpr float HighX = NX - 1 - ParticleRadius, HighY = NY - 1 - ParticleRadius;
    for (int i = 0; i < d_->count; ++i) {
        auto& p = d_->p[i];
        if (p.x < Low) { p.x = Low; p.vx = std::max(0.0f, p.vx); }
        if (p.x > HighX) { p.x = HighX; p.vx = std::min(0.0f, p.vx); }
        if (p.y < Low) { p.y = Low; p.vy = std::max(0.0f, p.vy); }
        if (p.y > HighY) { p.y = HighY; p.vy = std::min(0.0f, p.vy); }
    }
}

void Tank::transferToGrid() {
    std::fill(d_->u, d_->u + Cells, 0.0f);
    std::fill(d_->v, d_->v + Cells, 0.0f);
    std::fill(d_->weightU, d_->weightU + Cells, 0.0f);
    std::fill(d_->weightV, d_->weightV + Cells, 0.0f);
    std::fill(d_->density, d_->density + Cells, 0.0f);
    for (int y = 0; y < NY; ++y) {
        for (int x = 0; x < NX; ++x) d_->type[cell(x, y)] = (x == 0 || y == 0 || x == NX - 1 || y == NY - 1) ? Solid : Air;
    }
    for (int i = 0; i < d_->count; ++i) {
        const auto& p = d_->p[i];
        d_->type[cellOf(p.x, p.y)] = Fluid;
        const auto wu = weights(p.x, p.y - 0.5f), wv = weights(p.x - 0.5f, p.y);
        deposit(d_->u, wu, p.vx);
        deposit(d_->weightU, wu, 1);
        deposit(d_->v, wv, p.vy);
        deposit(d_->weightV, wv, 1);
        deposit(d_->density, weights(p.x - 0.5f, p.y - 0.5f), 1);
    }
    d_->fluidCount = 0;
    for (int y = 0; y < NY; ++y) {
        for (int x = 0; x < NX; ++x) {
            const int at = cell(x, y);
            if (d_->weightU[at] > 0) d_->u[at] /= d_->weightU[at];
            if (d_->weightV[at] > 0) d_->v[at] /= d_->weightV[at];
            if (x == 0 || d_->type[at] == Solid || d_->type[at - 1] == Solid) d_->u[at] = 0;
            if (y == 0 || d_->type[at] == Solid || d_->type[at - NX] == Solid) d_->v[at] = 0;
            // List of fluid cells for the pressure solve, with the sides that are not a wall
            if (d_->type[at] == Fluid) {
                const uint32_t open = (x > 1 ? 1u : 0u) | (x < NX - 2 ? 2u : 0u) | (y > 1 ? 4u : 0u) | (y < NY - 2 ? 8u : 0u);
                d_->fluidCells[d_->fluidCount++] = uint32_t(at) | open << 16;
            }
        }
    }
    std::memcpy(d_->oldU, d_->u, Cells * sizeof(float));
    std::memcpy(d_->oldV, d_->v, Cells * sizeof(float));
}

// Gauss-Seidel pressure solve with over-relaxation: removes the divergence of every fluid cell
void Tank::project() {
    constexpr float OverRelaxation = 1.75f;
    // OverRelaxation / number of open sides, indexed by the 4-bit open-sides mask
    float factor[16];
    for (int m = 0; m < 16; ++m) {
        const int sides = (m & 1) + (m >> 1 & 1) + (m >> 2 & 1) + (m >> 3 & 1);
        factor[m] = sides ? OverRelaxation / sides : 0;
    }
    for (int iteration = 0; iteration < PressureIterations; ++iteration) {
        for (int k = 0; k < d_->fluidCount; ++k) {
            const int at = int(d_->fluidCells[k] & 0xFFFF);
            const int open = int(d_->fluidCells[k] >> 16);
            float divergence = d_->u[at + 1] - d_->u[at] + d_->v[at + NX] - d_->v[at];
            // Drift compensation: over-packed cells push outwards, so the volume does not shrink
            divergence -= std::max(0.0f, d_->density[at] - d_->restDensity);
            const float correction = divergence * factor[open];
            if (open & 1) d_->u[at] += correction;
            if (open & 2) d_->u[at + 1] -= correction;
            if (open & 4) d_->v[at] += correction;
            if (open & 8) d_->v[at + NX] -= correction;
        }
    }
}

// FLIP keeps the detail of the markers' own motion, PIC adds stability. flipRatio blends them.
void Tank::transferToParticles() {
    for (int i = 0; i < d_->count; ++i) {
        auto& p = d_->p[i];
        for (int axis = 0; axis < 2; ++axis) {
            const auto b = axis == 0 ? weights(p.x, p.y - 0.5f) : weights(p.x - 0.5f, p.y);
            const float* current = axis == 0 ? d_->u : d_->v;
            const float* previous = axis == 0 ? d_->oldU : d_->oldV;
            float sum = 0, pic = 0, delta = 0;
            for (int k = 0; k < 4; ++k) {
                const int at = b.at[k], adjacent = at - (axis == 0 ? 1 : NX);
                if (adjacent < 0 || (d_->type[at] != Fluid && d_->type[adjacent] != Fluid)) continue;
                sum += b.w[k];
                pic += b.w[k] * current[at];
                delta += b.w[k] * (current[at] - previous[at]);
            }
            float& velocity = axis == 0 ? p.vx : p.vy;
            if (sum > 0.00001f) velocity = mix(pic / sum, velocity + delta / sum, d_->liquid.flipRatio) * 0.999f;
            velocity = clampf(velocity, -MaxSpeed, MaxSpeed);
        }
    }
}

// Froth: fast, churned liquid traps air and turns into froth, which slowly settles back into liquid.
// Lava crust: lava cools where it touches the air and melts again inside, or when it is stirred.
void Tank::updateMarks() {
    const Palette& liquid = d_->liquid;
    const bool lava = liquid.effect == Effect::Lava;
    if (!lava && liquid.foaminess <= 0) return;
    const float settle = Dt / liquid.foamLife;
    for (int i = 0; i < d_->count; ++i) {
        const auto& p = d_->p[i];
        const float speed = std::sqrt(p.vx * p.vx + p.vy * p.vy);
        float amount = d_->mark[i] / MarkScale;
        const int at = cellOf(p.x, p.y);
        const bool nearAir = d_->type[at - 1] == Air || d_->type[at + 1] == Air || d_->type[at - NX] == Air ||
                             d_->type[at + NX] == Air || d_->type[at] == Air;
        if (lava) {
            amount += nearAir ? settle : -1.5f * settle;
            amount -= smooth(8, 22, speed) * Dt * 2;
        } else {
            // Air gets trapped where the liquid churns at its surface
            if (nearAir) amount += liquid.foaminess * smooth(FoamSpeedLow * 0.5f, FoamSpeedHigh, speed) * Dt;
            amount -= settle;
        }
        d_->mark[i] = uint16_t(clampf(amount, 0, 1) * MarkScale);
    }
}

// Bubbles are carried by the flow and rise on top of it; they pop at the surface and start again
// from the bottom. Lava throws sparks instead: they jump out of the surface and fade in the air.
void Tank::updateBubbles(float gx, float gy) {
    const bool lava = d_->liquid.effect == Effect::Lava;
    for (int i = 0; i < d_->liquid.bubbles; ++i) {
        auto& b = d_->bubbles[i];
        b.age += Dt;
        if (b.age < 0) continue;
        if (lava) {
            b.vx += gx * 0.4f * Dt;  // sparks are light: they float before they fall
            b.vy += gy * 0.4f * Dt;
            b.x += b.vx * Dt;
            b.y += b.vy * Dt;
            if (b.age > 1.1f || b.x < 1 || b.x > NX - 1 || b.y < 1 || b.y > NY - 1) respawnBubble(i);
        } else {
            const float flowX = sample(d_->u, weights(b.x, b.y - 0.5f)), flowY = sample(d_->v, weights(b.x - 0.5f, b.y));
            const float wobble = std::sin(b.age * 9 + i * 1.7f) * 1.5f;
            b.x += (flowX + d_->upX * BubbleRise - d_->upY * wobble) * Dt;
            b.y += (flowY + d_->upY * BubbleRise + d_->upX * wobble) * Dt;
            const bool inside = b.x > 1 && b.x < NX - 1 && b.y > 1 && b.y < NY - 1;
            if (!inside || d_->type[cellOf(b.x, b.y)] != Fluid) respawnBubble(i);
        }
    }
}

void Tank::respawnBubble(int index) {
    auto& b = d_->bubbles[index];
    b = {0, 0, 0, 0, -d_->random() * (d_->liquid.effect == Effect::Lava ? 1.5f : 0.6f)};
    if (d_->count == 0) return;
    // Bubbles start deep in the liquid, sparks at its surface. A few random tries are enough.
    const bool lava = d_->liquid.effect == Effect::Lava;
    int best = -1;
    float bestScore = -1e9f;
    for (int attempt = 0; attempt < 6; ++attempt) {
        const int i = int(d_->random() * (d_->count - 1));
        const auto& p = d_->p[i];
        const float height = p.x * d_->upX + p.y * d_->upY;
        const float score = lava ? height + std::fabs(p.vx) * 0.1f + std::fabs(p.vy) * 0.1f : -height;
        if (score > bestScore) {
            bestScore = score;
            best = i;
        }
    }
    const auto& p = d_->p[best];
    b.x = p.x;
    b.y = p.y;
    if (lava) {
        const float side = (d_->random() - 0.5f) * 8;
        const float up = 6 + d_->random() * 8;
        b.vx = d_->upX * up - d_->upY * side + p.vx * 0.5f;
        b.vy = d_->upY * up + d_->upX * side + p.vy * 0.5f;
    }
}

// ---- Rendering

void Tank::capture() {
    if (!d_) return;
    buildSurface();
    std::memcpy(d_->shownBubbles, d_->bubbles, sizeof(d_->bubbles));
    d_->shownTime = d_->time;
}

void Tank::buildSurface() {
    // Marker speed and froth, spread bilinearly on the cell centres: smooth fields for the shading.
    // The physics is paused during capture(), so its weightU array is free to hold the weights.
    float* weight = d_->weightU;
    std::fill(d_->speed, d_->speed + Cells, 0.0f);
    std::fill(d_->froth, d_->froth + Cells, 0.0f);
    std::fill(weight, weight + Cells, 0.0f);
    for (int i = 0; i < d_->count; ++i) {
        const auto& p = d_->p[i];
        const auto w = weights(p.x - 0.5f, p.y - 0.5f);
        deposit(d_->speed, w, std::sqrt(p.vx * p.vx + p.vy * p.vy));
        deposit(d_->froth, w, d_->mark[i] / MarkScale);
        deposit(weight, w, 1);
    }
    for (int at = 0; at < Cells; ++at) {
        d_->hasMarkers[at] = weight[at] >= 0.05f;
        if (!d_->hasMarkers[at]) continue;
        d_->speed[at] /= weight[at];
        d_->froth[at] /= weight[at];
    }

    // Each marker adds a smooth bump to the density field...
    std::fill(d_->surface, d_->surface + SW * SH, uint16_t(0));
    constexpr float Radius = 1.08f;
    for (int i = 0; i < d_->count; ++i) {
        const auto& p = d_->p[i];
        const float cx = (p.x - 1) * ScaleX + 1, cy = (p.y - 1) * ScaleY + 1;
        const int minX = std::max(0, int(cx - Radius * ScaleX)), maxX = std::min(SW - 1, int(cx + Radius * ScaleX) + 1);
        const int minY = std::max(0, int(cy - Radius * ScaleY)), maxY = std::min(SH - 1, int(cy + Radius * ScaleY) + 1);
        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                const float dx = (x - cx) / ScaleX, dy = (y - cy) / ScaleY;
                const float q = 1 - (dx * dx + dy * dy) / (Radius * Radius);
                if (q > 0) {
                    uint16_t& s = d_->surface[y * SW + x];
                    s = uint16_t(std::min(65535, s + int(q * q * q * SurfaceScale + 0.5f)));
                }
            }
        }
    }
    // ...and a small separable blur joins the bumps into one smooth body
    uint16_t scratch[SW > SH ? SW : SH];
    for (int y = 0; y < SH; ++y) {
        uint16_t* row = d_->surface + y * SW;
        for (int x = 1; x < SW - 1; ++x) scratch[x] = uint16_t((row[x - 1] + 2u * row[x] + row[x + 1]) >> 2);
        for (int x = 1; x < SW - 1; ++x) row[x] = scratch[x];
    }
    for (int x = 0; x < SW; ++x) {
        uint16_t* column = d_->surface + x;
        for (int y = 1; y < SH - 1; ++y)
            scratch[y] = uint16_t((column[(y - 1) * SW] + 2u * column[y * SW] + column[(y + 1) * SW]) >> 2);
        for (int y = 1; y < SH - 1; ++y) column[y * SW] = scratch[y];
    }

    // Chamfer distance (3 = one sample, 4 = diagonal) to the nearest air, ignoring the walls.
    // Unlike a water-height lookup this stays continuous under overturning waves. Air is a clearly
    // empty sample: small gaps inside the body do not count, so they do not light up.
    for (int y = 0; y < SH; ++y) {
        for (int x = 0; x < SW; ++x) {
            const bool interior = x > 1 && x < SW - 2 && y > 1 && y < SH - 2;
            d_->depth[y * SW + x] = interior && d_->surface[y * SW + x] < 0.45f * SurfaceScale ? 0 : FarFromAir;
        }
    }
    const auto relax = [this](int at, int a, int b, int c, int d) {
        const int best = std::min({int(d_->depth[at]), d_->depth[a] + 3, d_->depth[b] + 3, d_->depth[c] + 4, d_->depth[d] + 4});
        d_->depth[at] = uint8_t(std::min(best, int(FarFromAir)));
    };
    for (int y = 1; y < SH; ++y) {
        for (int x = 1; x < SW - 1; ++x) {
            const int at = y * SW + x;
            relax(at, at - 1, at - SW, at - SW - 1, at - SW + 1);
        }
    }
    for (int y = SH - 2; y >= 0; --y) {
        for (int x = SW - 2; x > 0; --x) {
            const int at = y * SW + x;
            relax(at, at + 1, at + SW, at + SW - 1, at + SW + 1);
        }
    }
    d_->rowIndex[0] = d_->rowIndex[1] = -1;
}

// Colour of the liquid at every sample of one row of the surface field
void Tank::shadeRow(int row, const Palette& palette) {
    Color* out = d_->rows + (row & 1) * SW;
    d_->rowIndex[row & 1] = row;
    const bool lava = palette.effect == Effect::Lava;
    const Color deep = toColor(palette.deep), shallow = toColor(palette.shallow), rim = toColor(palette.rim);
    const Color highlight = toColor(palette.highlight), foamColor = toColor(palette.foam);
    const uint16_t* surface = d_->surface;
    const auto s = [surface](int at) { return surface[at] * (1 / SurfaceScale); };
    const float t = d_->shownTime;
    const int up = std::max(row - 1, 0) * SW, here = row * SW, down = std::min(row + 1, SH - 1) * SW;
    // Grid row of this sample row, for the per-cell fields
    const float gy = clampf((row - 1) / ScaleY + 1 - 0.5f, 0, NY - 1.001f);
    const int gy0 = int(gy);
    const float ty = gy - gy0;
    // A cell without markers takes the value of its largest neighbour, so the fields reach the edge
    const auto fieldAt = [this](const float* field, int at) {
        if (d_->hasMarkers[at]) return field[at];
        float best = 0;
        if (at % NX > 0) best = std::max(best, field[at - 1]);
        if (at % NX < NX - 1) best = std::max(best, field[at + 1]);
        if (at >= NX) best = std::max(best, field[at - NX]);
        if (at < Cells - NX) best = std::max(best, field[at + NX]);
        return best;
    };
    const auto bilinear = [&fieldAt](const float* field, int at, float tx, float ty2) {
        return mix(mix(fieldAt(field, at), fieldAt(field, at + 1), tx), mix(fieldAt(field, at + NX), fieldAt(field, at + NX + 1), tx), ty2);
    };
    for (int x = 0; x < SW; ++x) {
        const int l = std::max(x - 1, 0), r = std::min(x + 1, SW - 1);
        const float density = s(here + x);
        const float gx = s(here + r) - s(here + l), gyy = s(down + x) - s(up + x);
        const float inv = 1 / std::sqrt(gx * gx + gyy * gyy + 0.08f);
        const float nx = -gx * inv, ny = -gyy * inv;  // surface normal, pointing to the air
        const float depth = d_->depth[here + x] / 3.0f;
        const float shallowness = 1 / (1 + depth * palette.absorption);
        // 1 at the surface, 0 inside. Gated by the distance to the air, so the small density
        // ripples of the marker lattice and tiny gaps inside the body do not shine.
        const float nearAir = 1 - smooth(1.0f, 3.5f, depth);
        const float edge = (1 - smooth(1.05f, 1.9f, density)) * nearAir;
        const float facing = std::max(0.0f, nx * -0.45f + ny * -0.85f);  // towards the light
        const float spec = facing * facing * facing * facing * edge;
        const float rimLight = edge * (0.25f + 0.75f * facing);

        const float fx = clampf((x - 1) / ScaleX + 1 - 0.5f, 0, NX - 1.001f);
        const int fx0 = int(fx);
        const float tx = fx - fx0;
        const int at = cell(fx0, gy0);
        const float speed = bilinear(d_->speed, at, tx, ty);
        const float marked = bilinear(d_->froth, at, tx, ty);

        Color c = mix(deep, shallow, shallowness);
        if (lava) {
            // Magma: hot veins that drift with time, under a dark crust broken by glowing cracks
            // Magma: two rotated octaves of noise drift through the body as hot veins
            const float n1 = valueNoise(x * 0.10f + t * 0.25f, row * 0.12f - t * 0.10f);
            const float n2 = valueNoise(x * 0.17f - row * 0.11f - t * 0.30f, x * 0.11f + row * 0.17f + t * 0.20f);
            const float veins = n1 * 0.6f + n2 * 0.4f;
            c = mix(c, highlight, smooth(0.5f, 0.8f, veins) * 0.75f * (1 - shallowness * 0.6f));
            // Crust: a dark skin under the surface where the lava has been still long enough to cool,
            // broken by glowing cracks (the contour lines of a domain-warped noise)
            const float crust = (1 - smooth(2.0f, 5.0f, depth)) * smooth(0.1f, 0.45f, marked);
            const float warp = valueNoise(x * 0.09f, row * 0.09f + t * 0.05f) * 3;
            const float cracks = 1 - smooth(0.02f, 0.08f, std::fabs(valueNoise(x * 0.2f + warp, row * 0.2f - warp) - 0.5f));
            const float flicker = 0.8f + 0.2f * valueNoise(x * 0.3f + t * 2.0f, row * 0.3f);
            c = mix(c, scale(foamColor, 0.8f + 0.4f * hash(x, row)), crust * (1 - cracks));
            c = add(c, rim, crust * cracks * flicker * 0.9f);
            c = add(c, rim, rimLight * 0.25f);
        } else {
            c = add(c, rim, rimLight * 0.35f);
            c = add(c, highlight, spec * 0.55f);
            // Fast crests turn white
            const float crest = smooth(FoamSpeedLow, FoamSpeedHigh, speed) * (1 - smooth(0.5f, 3.0f, depth)) * 0.8f;
            c = mix(c, foamColor, crest);
            // Froth: opaque, with a fine bubbly texture
            const float froth = smooth(0.12f, 0.5f, marked);
            if (froth > 0) c = mix(c, scale(foamColor, 0.86f + 0.14f * hash(x, row)), froth * 0.95f);
        }
        out[x] = c;
    }
}

bool Tank::render(uint16_t* pixels, size_t count, const Palette& palette, bool swapBytes) {
    if (!d_ || !pixels || count < size_t(RenderWidth) * RenderHeight) return false;
    d_->rowIndex[0] = d_->rowIndex[1] = -1;  // the palette may have changed

    // Pixel column -> surface sample column and weight
    int16_t column[RenderWidth];
    float columnWeight[RenderWidth];
    for (int x = 0; x < RenderWidth; ++x) {
        const float fx = clampf(1 + (x - GlassLeft) / (GlassRight - GlassLeft) * (SW - 3), 0, SW - 1.001f);
        column[x] = int16_t(fx);
        columnWeight[x] = fx - column[x];
    }
    const Color top = toColor(palette.backgroundTop), bottom = toColor(palette.backgroundBottom);
    const Color glass = toColor(palette.glass);

    for (int y = 0; y < RenderHeight; ++y) {
        const float fy = clampf(1 + (y - GlassTop) / (GlassBottom - GlassTop) * (SH - 3), 0, SH - 1.001f);
        const int row = int(fy);
        const float ty = fy - row;
        for (int r = row; r <= row + 1; ++r) {
            if (d_->rowIndex[r & 1] != r) shadeRow(r, palette);
        }
        const Color* shade0 = d_->rows + (row & 1) * SW;
        const Color* shade1 = d_->rows + ((row + 1) & 1) * SW;
        const uint16_t* s0 = d_->surface + row * SW;
        const uint16_t* s1 = s0 + SW;
        const Color background = mix(top, bottom, float(y) / RenderHeight);
        const float cornerY = std::max(GlassTop + 3 - y, y - (GlassBottom - 3));
        uint16_t* out = pixels + size_t(y) * RenderWidth;

        for (int x = 0; x < RenderWidth; ++x) {
            Color c = background;
            // Signed distance to the glass, with rounded corners
            float wall = std::min(std::min(x - GlassLeft, GlassRight - x), std::min(y - GlassTop, GlassBottom - y));
            const float cornerX = std::max(GlassLeft + 3 - x, x - (GlassRight - 3));
            if (cornerX > 0 && cornerY > 0) wall = 3 - std::sqrt(cornerX * cornerX + cornerY * cornerY);
            if (wall >= -1 && wall < 0.6f) c = add(c, glass, 0.55f);
            if (wall > 0) {
                const int ix = column[x];
                const float tx = columnWeight[x];
                const float density = mix(mix(s0[ix], s0[ix + 1], tx), mix(s1[ix], s1[ix + 1], tx), ty) * (1 / SurfaceScale);
                const float coverage = smooth(0.72f, 0.98f, density);
                if (coverage > 0) {
                    const Color a = mix(shade0[ix], shade0[ix + 1], tx), b = mix(shade1[ix], shade1[ix + 1], tx);
                    c = mix(c, mix(a, b, ty), coverage);
                }
                // Scale marks on the left of the glass, like a measuring cup
                const int fromBottom = int(GlassBottom) - y;
                if (x < GlassLeft + (fromBottom % 40 == 0 ? 7 : 4) && fromBottom > 0 && fromBottom % 10 == 0) c = add(c, glass, 0.35f);
                // Two soft diagonal reflections on the front glass
                const float diagonal = x + 0.7f * y;
                const float glare = std::max(0.0f, 1 - std::fabs(diagonal - RenderWidth * 0.30f) / 9) +
                                    0.6f * std::max(0.0f, 1 - std::fabs(diagonal - RenderWidth * 0.30f - 22) / 4);
                c = add(c, glass, glare * 0.09f);
            }
            const uint16_t pixel = rgb565(c, x, y);
            out[x] = swapBytes ? swap16(pixel) : pixel;
        }
    }
    drawBubbles(pixels, palette, swapBytes);
    return true;
}

// Bubbles: a light ring with a bright dot, only where there is liquid. Sparks: a glowing dot that fades.
void Tank::drawBubbles(uint16_t* pixels, const Palette& palette, bool swapBytes) const {
    const bool lava = palette.effect == Effect::Lava;
    const Color color = toColor(palette.bubble);
    const int n = std::min(int(palette.bubbles), MaxBubbles);
    for (int i = 0; i < n; ++i) {
        const auto& b = d_->shownBubbles[i];
        if (b.age < 0) continue;
        const float px = GlassLeft + (b.x - 1) * PixelsX, py = GlassTop + (b.y - 1) * PixelsY;
        if (!lava) {
            const int sx = int(clampf((b.x - 1) * ScaleX + 1, 0, SW - 1)), sy = int(clampf((b.y - 1) * ScaleY + 1, 0, SH - 1));
            if (d_->surface[sy * SW + sx] < SurfaceScale) continue;
        }
        const float radius = lava ? 1.0f : palette.bubbleSize;
        const float strength = lava ? clampf(1.2f - b.age, 0, 1) : std::min(1.0f, b.age * 4);  // fade in / out
        const int reach = int(radius + 1.5f);
        for (int dy = -reach; dy <= reach; ++dy) {
            for (int dx = -reach; dx <= reach; ++dx) {
                const int x = int(px) + dx, y = int(py) + dy;
                if (x <= GlassLeft || x >= GlassRight || y <= GlassTop || y >= GlassBottom) continue;
                const float ox = x + 0.5f - px, oy = y + 0.5f - py;
                const float distance = std::sqrt(ox * ox + oy * oy);
                float weight;
                if (lava) {
                    weight = 1 - smooth(0.3f, radius + 1.2f, distance);
                } else {
                    const float ring = 1 - smooth(0.0f, 0.8f, std::fabs(distance - radius));
                    const float glint = 1 - smooth(0.0f, 0.9f, std::sqrt((ox + radius * 0.4f) * (ox + radius * 0.4f) + (oy + radius * 0.4f) * (oy + radius * 0.4f)));
                    weight = std::max(ring * 0.6f, glint * 0.9f) * (distance < radius + 1 ? 1.0f : 0.0f);
                }
                weight *= strength;
                if (weight <= 0.01f) continue;
                uint16_t& pixel = pixels[size_t(y) * RenderWidth + x];
                const Color under = fromRgb565(swapBytes ? swap16(pixel) : pixel);
                const uint16_t result = rgb565(lava ? add(under, color, weight) : mix(under, color, weight), x, y);
                pixel = swapBytes ? swap16(result) : result;
            }
        }
    }
}

// ---- Diagnostics

Stats Tank::stats() const {
    Stats out;
    if (!d_) {
        out.finite = false;
        return out;
    }
    out.particles = d_->count;
    for (int i = 0; i < d_->count; ++i) {
        const auto& p = d_->p[i];
        out.finite = out.finite && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.vx) && std::isfinite(p.vy) &&
                     p.x >= 1 && p.x <= NX - 1 && p.y >= 1 && p.y <= NY - 1;
        out.centerX += p.x;
        out.centerY += p.y;
        out.maximumSpeed = std::max(out.maximumSpeed, std::sqrt(p.vx * p.vx + p.vy * p.vy));
    }
    if (out.particles) {
        out.centerX /= out.particles;
        out.centerY /= out.particles;
    }
    int cells = 0;
    for (int k = 0; k < d_->fluidCount; ++k) {
        const int at = int(d_->fluidCells[k] & 0xFFFF);
        out.meanDivergence += std::fabs(d_->u[at + 1] - d_->u[at] + d_->v[at + NX] - d_->v[at]);
        ++cells;
    }
    if (cells) out.meanDivergence /= cells;
    return out;
}

void demoGravity(float seconds, float& gx, float& gy) {
    constexpr float Tau = 6.28318530718f;
    gx = 0.68f * std::sin(seconds * Tau / 9.6f);
    gy = std::sqrt(1 - gx * gx);
}

}  // namespace liquids
