# ESP32-Liquids

**A tank of liquid on an M5StickC Plus. Tilt it, turn it over, shake it: water sloshes, beer foams, cola fizzes and lava cracks.**

<p align="center">
  <img src="docs/images/demo.gif" alt="An M5StickC Plus showing a tank of blue water: tilted left and right, turned a full circle so the water falls around the tank, shaken into waves and splashed" width="620">
</p>

[![Platform](https://img.shields.io/badge/platform-ESP32-blue.svg)](https://www.espressif.com/en/products/socs/esp32)
[![Device](https://img.shields.io/badge/device-M5StickC%20Plus-FF6A13.svg)](#hardware)
[![Framework](https://img.shields.io/badge/framework-Arduino-00979D.svg)](https://www.arduino.cc/)
[![License](https://img.shields.io/badge/license-Apache--2.0-green.svg)](LICENSE)

The screen is a small glass tank half full of liquid. The accelerometer sets the direction of gravity, so the liquid stays level when you tilt the device, falls around the tank when you turn it over, and sloshes when you shake it. Under the hood it is a real fluid simulation (PIC/FLIP, the method used for water in films and games), shrunk to fit an ESP32: about 2,000 particles that are never drawn, turned into one smooth, shaded body of liquid.

Button B changes the liquid. Each one has its own colour and viscosity, and some have their own tricks: beer has a head of foam that grows when you shake it, cola fizzes, and lava glows under a dark crust that cracks when you stir it.

## Features

- 🌊 **Real fluid physics**: waves that overturn, break into droplets and merge again, at a fixed 60 Hz step.
- 📱 **Tilt, turn and shake**: the accelerometer's slow part tilts the tank, its fast part (your shakes) pushes the liquid like a real container.
- 🍺 **Six liquids**: water, beer, cola, lava, slime and mercury.
- 🫧 **Foam and bubbles**: froth forms where the liquid churns at its surface, floats to the top and settles back; bubbles rise with the flow.
- 🌋 **Living lava**: drifting hot veins, a cooling crust with glowing cracks, and sparks.
- ⚡ **Both cores**: the physics runs on core 0 while core 1 draws.
- 🖥️ **PC simulator** that runs the real sketch and generates every image in this README.

## The liquids

<p align="center">
  <img src="docs/images/liquids.gif" alt="Beer with a creamy head, shaken until more foam forms; cola fizzing, with brown foam that fades in seconds; orange lava with a dark cracked crust and sparks" width="620">
</p>

<p align="center">
  <img src="docs/images/liquids.png" alt="The same tank with water, beer, cola, lava, slime and mercury" width="720">
</p>

| Liquid | Viscosity | Extras |
|---|---|---|
| Water | Thin | White crests on fast waves |
| Beer | Thin | Thick head of foam that lasts ~25 s, bubbles |
| Cola | Thin | Lots of bubbles, brown foam gone in a few seconds |
| Lava | Thick | Hot veins, crust with glowing cracks, sparks |
| Slime | Thick | A few big, slow bubbles |
| Mercury | Very thin | Metallic shading |

## How it works

<p align="center">
  <img src="docs/images/markers.png" alt="Left: the particles of the simulation as dots. Right: the same moment as drawn on the screen" width="620">
</p>

**Fluid motion (PIC/FLIP).** About 2,000 particles carry the liquid's position and velocity (left image). Every step, at 60 Hz, they:

1. Fall with the current gravity and move.
2. Push each other apart so they do not bunch up. They are sorted by cell first, so each pair is checked only once.
3. Hand their velocities to a 58×33 grid.
4. On the grid, a pressure solve removes any compression, so the liquid keeps its volume.
5. Take the corrected motion back. 95% of it is the change computed on the grid (FLIP, lively), 5% the grid velocity itself (PIC, stable). Lowering that ratio is what makes lava and slime thick.

**One smooth body.** The particles are never drawn. Each one adds a soft bump to a density field at half the screen resolution, the field is blurred, and its outline becomes the surface of the liquid (right image). A distance transform measures how far each point is from the air, even under a breaking wave. That distance gives the colour depth, the bright rim along the surface and where foam can form.

**Shaking.** The accelerometer measures gravity minus the device's own acceleration, which is exactly the gravity a liquid feels inside a moving container. The sketch splits the reading into a slow part (the tilt) and a fast part (the shakes), and amplifies the fast part, because a 2 cm screen barely moves.

**Foam.** Every particle carries a froth value. Fast liquid next to the air traps air and turns into froth. Below the surface, froth feels less gravity, so the heavier liquid sinks and the froth floats up. Then it slowly turns back into liquid. For lava, the same value is the crust: lava cools where it touches the air and melts again when it is stirred.

**Speed.** The physics runs in its own FreeRTOS task on core 0. The loop on core 1 only pauses the physics while `capture()` reads the particles, then shades the frame on its own. The shading is computed once per field sample, about 8,400 of them, and interpolated to the 32,400 pixels. If the ESP32 cannot keep up, the simulation slows down instead of stalling.

## Hardware

| Device | Status | Notes |
|---|---|---|
| M5StickC Plus | ✅ Tested on hardware | 240×135, the image fits the screen exactly |
| M5Stack Core2 | 🟡 Not tested on hardware | 320×240: the image is scaled and centred. Its IMU axes may differ: see `ImuXSign` / `ImuYSign` |

The sketch uses [M5Unified](https://github.com/m5stack/M5Unified), so other M5Stack devices with a screen and an IMU should work too, but they have not been compiled or tested.

Memory: the tank uses 156,600 bytes of heap, in blocks under 40 KB, plus a 64,800-byte static framebuffer. If there is not enough RAM, the screen says so.

## Controls

| Input | Action |
|---|---|
| Tilt / turn | Gravity follows the device |
| Shake | The liquid sloshes; beer and cola foam up |
| Button A | Splash (alternates left, right, middle) |
| Hold A | Refill the tank |
| Button B | Next liquid |
| Hold B | Automatic rocking on / off |
| Power button (short press) | Frame rate, simulation speed and gravity arrow |

Lying flat, the screen feels no gravity in its own plane and the liquid floats. That is correct for a 2D tank seen from the side. Without an IMU, the tank starts in automatic rocking mode.

## Getting started

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. In **File → Preferences → Additional boards manager URLs**, add:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. In **Tools → Board → Boards Manager**, install **esp32 by Espressif Systems** (tested with **4.0.0**).
4. In **Tools → Manage Libraries**, install **M5Unified** (tested with **0.3.1**). It installs **M5GFX** (0.3.1) too.
5. Open [Liquids/Liquids.ino](Liquids/Liquids.ino).
6. Select **Tools → Board → esp32 → M5StickCPlus** (or **M5Core2**) and the serial port, then **Upload**.

With `arduino-cli`:

```bash
arduino-cli compile -b esp32:esp32:m5stack_stickc_plus Liquids
arduino-cli upload -b esp32:esp32:m5stack_stickc_plus -p <port> Liquids
```

## Configuration

Everything is in [Liquids/Config.h](Liquids/Config.h); the liquids are in [Liquids/Themes.h](Liquids/Themes.h).

| Constant | Default | Purpose |
|---|---:|---|
| `GridWidth`, `GridHeight` | 58, 33 | Physics resolution, including a one-cell wall |
| `InitialFill` | 0.46 | How full the tank is |
| `MaxParticles` | 2100 | Particle capacity; raise it with the fill |
| `PressureIterations` | 32 | Pressure solve quality / CPU cost |
| `Gravity` | 32 | Grid cells / s² for 1 g |
| `SimulationHz` | 60 | Fixed physics step |
| `MaxStepsPerUpdate` | 4 | Above this backlog the simulation slows down |
| `MaxBubbles` | 48 | Bubbles and sparks |
| `FrothBuoyancy` | 0.8 | How much lighter froth is than liquid |
| `FoamSpeedLow`, `FoamSpeedHigh` | 12, 30 | Speeds where crests start / finish turning white |
| `TiltSmoothingMs` | 120 | Separates the tilt from the shakes |
| `ShakeGain` | 2.5 | How strongly shakes move the liquid |
| `FrameIntervalMs` | 25 | Display frame limit (40 fps) |
| `ImuXSign`, `ImuYSign` | -1, -1 | Accelerometer to screen axes; flip one if the liquid falls the wrong way |

A new liquid is one more line in `Themes.h`: colours, viscosity (`flipRatio`), foam, bubbles and effect.

## Simulator and tests

[tools/simulator](tools/simulator) builds the real sketch on a PC against a fake `M5Unified.h`. A script moves the accelerometer and presses the buttons, and the simulator records the screen inside a drawn M5StickC Plus. It needs CMake, a C++17 compiler and [ImageMagick](https://imagemagick.org/):

```bash
./tools/simulator/make_images.sh
```

That regenerates every image in [docs/images](docs/images). The physics checks build with the same CMake project. They cover settling, volume, tilt, splash, shaking, every liquid, buffer bounds, bad input and frame-rate independence:

```bash
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Project structure

```text
Liquids/
├── Liquids.ino   the sketch: IMU, buttons, physics task, drawing
├── Tank.h/.cpp   the simulation and the renderer (no Arduino dependencies)
├── Themes.h      the liquids
└── Config.h      settings
tests/            physics checks (CTest)
tools/simulator/  PC simulator and image script
docs/images/      generated images
```

## References

- Matthias Müller, [*How to write a FLIP Water Simulator*](https://matthias-research.github.io/pages/tenMinutePhysics/18-flip.pdf) (Ten Minute Physics). The method used here; this repository is an original C++ implementation.
- [V4C38/esp32-fluidbox](https://github.com/V4C38/esp32-fluidbox) inspired the idea of a handheld tank of liquid. It draws the particles as discs; this project draws a continuous surface. No code is shared.

## License

[Apache License 2.0](LICENSE). Made by [Luis Llamas](https://www.luisllamas.es).
