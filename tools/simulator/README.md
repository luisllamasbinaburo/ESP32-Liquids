# Liquids simulator

Runs the real sketch on a PC. `main.cpp` includes `Liquids/Liquids.ino` and compiles it with `Liquids/Tank.cpp` against
the fake headers in [fake/](fake): `Arduino.h` (simulated time) and `M5Unified.h` (a 240×135 RGB565 screen, an
`M5Canvas` on the sketch's buffer, buttons and an accelerometer driven by a script). There is no separate
animation: every image is the sketch's own output.

Without FreeRTOS the sketch runs the physics in `loop()` instead of in a task on core 0; the physics and the
drawing are the same code.

## Generate the images

Needs CMake, a C++17 compiler (Visual Studio 2022 on Windows) and ImageMagick (`magick`). From the repository root:

```bash
./tools/simulator/make_images.sh
```

| Output | Content |
|---|---|
| `docs/images/demo.gif` | Water: rocked, turned a full circle, shaken and splashed |
| `docs/images/liquids.gif` | Beer and cola shaken until they foam, then lava |
| `docs/images/liquids.png` | Every liquid |
| `docs/images/markers.png` | The simulation particles next to the drawn liquid |

The sketch draws at 40 fps; the GIFs keep every other frame (20 fps). The frames stay in `tools/simulator/frames/`
(ignored by git).

## What it does not simulate

The ESP32's speed, its memory layout, the IMU's real axes and noise, and the display bus. Those need the device.
Use the overlay (short press on the power button) to see the frame rate, the simulation speed and the gravity arrow.
