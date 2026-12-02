# Deep Zoom

A Mandelbrot and Julia set explorer with smooth colour gradients, deep zoom
far past the limits of double precision, and video export to MP4 or PNG frames.

**[Download for Windows (latest release)](https://github.com/glenwrhodes/DeepZoom/releases/latest)**:
a zip with `deepzoom.exe`, the example zoom paths and this README. Windows 10
or 11, 64-bit, and a graphics card or chip with OpenGL 3.3. No installer and
no runtime to install: unzip and run.

[![Build and release](https://github.com/glenwrhodes/DeepZoom/actions/workflows/build.yml/badge.svg)](https://github.com/glenwrhodes/DeepZoom/actions/workflows/build.yml)

C++20, OpenGL 3.3, GLFW, CMake.

© 2026 Tiny Moosh Games Inc. All rights reserved.

## Download and run

1. Download `DeepZoom-windows.zip` from the
   [latest release](https://github.com/glenwrhodes/DeepZoom/releases/latest)
   and unzip it.
2. Double-click `deepzoom.exe` in the `DeepZoom` folder to open the explorer
   window, or run it from a terminal for the off-screen modes below.

The exe is not code-signed, so Windows SmartScreen may say "Windows protected
your PC" the first time. Choose **More info**, then **Run anyway**.

Every push to `main` is built on a clean Windows machine by GitHub Actions. It
is tested there, published as a new release, and becomes the latest download.

## What it does

- **GPU rendering with smooth colouring.** A fragment shader computes the
  continuous ("normalised") iteration count of every pixel, so colours blend
  with no banding. A second pass maps the counts through a looping colour
  gradient and averages supersamples in linear light. Five palettes: `ultra`,
  `fire`, `ice`, `electric`, `grey`.
- **Deep zoom, to a view 1e-32 high** (a magnification of about 3·10^32).
  Plain doubles turn into blocks at around 10^13.
- **Minibrots at depth.** It finds the small copies of the Mandelbrot set hidden
  deep in the boundary, and renders them even when their surroundings need
  over a million iterations per pixel. The example path ends on one 9·10^-33
  across.
- **Zoom paths and video export.** Record keyframes in the window, or write a
  path file. Then render it off screen, straight to an H.264 MP4 through ffmpeg
  or to numbered PNG frames.
- **Three ways to run without showing a window:** `--render`, `--still`
  and `--check`.

## How the deep zoom works

1. **192-bit numbers.** The view centre, keyframes and reference orbits use
   192-bit fixed point: a 32-bit integer part and 160 fraction bits, about 48
   significant digits (`src/core/BigFixed.*`). One iteration costs about 60 ns
   on the CPU.
2. **Perturbation.** The CPU iterates one reference point at 192-bit
   precision. The GPU iterates only each pixel's *difference* from that
   reference: `dz' = 2·Z·dz + dz² + dc`. Those differences are tiny numbers that
   ordinary 32-bit floats hold perfectly well (`src/core/ReferenceOrbit.*`,
   `src/gfx/shaders/fractal.frag`).
3. **Rebasing** (Zhuoran, 2021). When a pixel's orbit passes closer to 0 than
   its difference from the reference, the pixel restarts against a critical
   orbit with `dz = z`. This removes perturbation "glitches" without extra
   reference points. For Julia sets the rebase target is the critical orbit of
   the Julia constant.
4. **Reference choice.** If the view centre escapes early, a grid of candidate
   points is searched for the longest-lived orbit. Near a minibrot, the path
   (or `--minibrot`) names its *nucleus* instead. That point's orbit returns to
   exactly 0 every *p* iterations, so one period is stored and pixels rebase
   cleanly once per period.
5. **Bilinear approximation (BLA)** (Zhuoran, 2021). While a pixel's difference
   is tiny, an iteration is linear to float precision: `dz' ≈ A·dz + B·dc`.
   Linear steps compose, so the CPU builds a table of steps 1, 2, 4, 8, ...
   iterations long, each with a radius it is valid in. The shader then jumps
   thousands of iterations at a time (`src/core/Bla.*`). Near the period-8,007
   minibrot in the example, a pixel needs up to 1.2 million iterations but only
   a few dozen steps per period. On the CPU that is about 14 times faster than
   iterating, and the GPU draws a 96×54 test image of it in 18 ms.
6. **Finding minibrots** (`src/core/MinibrotFinder.*`). The ball method finds
   the lowest period whose nucleus lies within a radius of a point. Newton's
   method (192-bit values, double derivative) finds the nucleus. The
   Munafo/Heiland-Allen estimate gives its size and rotation, which says how to
   frame it.

The shader only uses 32-bit floats, so it runs on GPUs without 64-bit shader
support, integrated Intel chips included. That float range is what sets the
1e-32 depth limit (see Limits). The CPU renderer in
`src/core/CpuRenderer.*` runs the identical algorithm. Tests and `--check`
use it as ground truth.

## Building

Requires CMake 3.24+ and a C++20 compiler (tested with Visual Studio 2022 and GCC 13 on Linux; CI also builds it on macOS).
GLFW 3.4 and doctest are downloaded by CMake into `build/_deps`.
`stb_image_write.h` is in `third_party/`.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The program is `build/bin/Release/deepzoom.exe`. The example paths are copied
next to it. The C++ runtime is linked statically, so the exe needs no Visual
C++ Redistributable. `pwsh tools/package.ps1` packs `dist/DeepZoom-windows.zip`.
`pwsh tools/verify_package.ps1 -Zip dist/DeepZoom-windows.zip` unzips it into
an empty folder and runs the packed exe, the same way CI does.

### macOS and Linux

The same CMake project builds on macOS (Apple Silicon or Intel) and Linux. On
macOS only the Xcode command line tools and CMake are needed
(`xcode-select --install`, `brew install cmake ffmpeg`). On Linux install
the GLFW build dependencies first (Debian/Ubuntu: `sudo apt install
build-essential cmake xorg-dev libgl1-mesa-dev`; add `-DGLFW_BUILD_WAYLAND=OFF`
below if `wayland-scanner` is not installed).

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The program is `build/bin/deepzoom`. `tools/package.sh` packs
`dist/DeepZoom-<platform>.zip`. macOS ships OpenGL 3.3 core (up to 4.1), which
is all the program needs; Apple has deprecated OpenGL but still includes it.
A binary downloaded from the internet carries the quarantine flag; run
`xattr -d com.apple.quarantine deepzoom` once (the binary is ad-hoc signed,
not notarised). Dual-GPU hints are Windows-only; `--gpu` has no effect elsewhere.

## Running

```
deepzoom                                   interactive window
deepzoom --render paths/seahorse_40s.dzpath --video zoom.mp4 --size 1280x720 --fps 30 --ssaa 2
deepzoom --render paths/seahorse_40s.dzpath --out frames --size 1280x720 --fps 30 --ssaa 2
deepzoom --still out.png --re -0.7436438870371587047521915061147 --im 0.1318259042053119704931320563851 --scale 1e-20
deepzoom --still out.png --path paths/seahorse_40s.dzpath --at 30
deepzoom --find-minibrot --re X --im Y --scale R   find a minibrot near a point, print path lines
deepzoom --check                           self-test, then exit
deepzoom --ui-test DIR                     scripted test of the window controls, screenshots to DIR
deepzoom --help
```

View options (for `--still` and the window): `--fractal mandelbrot|julia`,
`--julia RE,IM`, `--re X`, `--im Y`, `--scale S` (height of the view),
`--iterations N` (default: automatic for the depth), `--palette NAME`,
`--period P` (iterations per palette cycle), `--offset O`,
`--minibrot RE,IM,PERIOD` (use that nucleus as the reference). Options also accept
`--name=value`, which is handy for negative numbers.

### No window, no screen capture

`--render`, `--still`, `--check` and `--ui-test` create an OpenGL context on a
GLFW window that is **never shown**. Everything is drawn into an off-screen
framebuffer and read back directly, and nothing is captured from the screen.
`--check --no-gpu` skips the GPU entirely.

### Making the video

Straight to MP4 (needs [ffmpeg](https://ffmpeg.org/download.html) on PATH):

```
deepzoom --render paths/seahorse_40s.dzpath --video zoom.mp4 --size 1280x720 --fps 30 --ssaa 2
```

The frames are piped straight into ffmpeg as raw pixels, with no files in
between. The result is H.264 (libx264, CRF 16, `yuv420p`, `+faststart`), which
plays anywhere. The width and height must be even. Without ffmpeg on PATH,
`--video` stops at once with a message saying so. Add `--out DIR` to keep the
PNG frames as well.

PNG frames only, to encode yourself:

```
deepzoom --render paths/seahorse_40s.dzpath --out frames --size 1280x720 --fps 30 --ssaa 2
ffmpeg -framerate 30 -i frames/frame_%05d.png -c:v libx264 -pix_fmt yuv420p -crf 16 zoom.mp4
```

`paths/seahorse_40s.dzpath` gives 1,201 frames (40 s at 30 fps). It zooms from
the whole set into Seahorse Valley, down to a view 2e-25 high. Measured on the
development laptop:

| GPU | `--ssaa 2` (2x2 supersampling) | `--ssaa 1` |
| --- | --- | --- |
| NVIDIA RTX 4090 Laptop | about 3.5 minutes (`--video`: 3 min 11 s, a 310 MB MP4) | under 2 minutes |
| Intel Iris Xe (`--gpu integrated`) | about 35 minutes (estimate from sampled frames) | about 10 minutes (estimate) |

The deepest frames cost the most (about 70,000 iterations). The CPU computes
the next frame's reference orbit and encodes PNGs on background threads while
the GPU draws. `--frames A..B` renders part of a path, for example to split a
long render or redo a few frames.

`paths/julia_spiral_20s.dzpath` is a shorter Julia set example.

**The deepest example**, `paths/minibrot_1e32_36s.dzpath`, gives 1,081 frames
(36 s at 30 fps). It zooms from the whole set to a complete minibrot of period
8,007 next to the Seahorse point. The last frame is 2.7e-32 high, magnified
1.1·10^32 times, which is as deep as the renderer goes. Its surroundings need up
to 1.2 million iterations per pixel.

```
deepzoom --render paths/minibrot_1e32_36s.dzpath --video minibrot.mp4 --size 1280x720 --fps 30 --ssaa 2
```

It took **6 min 17 s** on the RTX 4090 (a 265 MB MP4). On the Intel Iris Xe,
sampled frames took 2.6 to 7.7 s each, so roughly an hour for the whole path
with `--ssaa 2`, or about a quarter of that with `--ssaa 1`.

To make your own minibrot path, zoom in the window until a minibrot (or the
spiral around one) is in view. Then give its position and the view's height to
`--find-minibrot`. It prints the nucleus and a ready-to-paste path:

```
deepzoom --find-minibrot --re -0.743643887037158704752191506114774 --im 0.131825904205311970493132056385139 --scale 1e-30
```

### Interactive controls

| Input | Action |
| --- | --- |
| Mouse wheel | zoom about the cursor |
| Left drag | pan |
| M / J | Mandelbrot / Julia set for the point under the cursor |
| P, Shift+P | next / previous palette |
| - / = | shorter / longer colour period |
| O, Shift+O | rotate the palette; C toggles colour cycling |
| [ / ] | fewer / more iterations; A returns to automatic |
| K | add the current view as a keyframe |
| Backspace | remove the last keyframe |
| S | save the keyframes to the `--path` file (default `recorded.dzpath`) |
| V | play the recorded path |
| R | reset the view; H prints help; Esc quits |

Keyframes are spaced 3 seconds per factor of 10 of zoom (at least 1 s). Edit
the saved file to change the timing.

## Zoom path files

```
deepzoom-path 1
fractal mandelbrot              # or julia (then: julia RE IM)
minibrot RE IM PERIOD           # optional: this nucleus is every frame's reference
palette ultra
key time=0  re=-0.75 im=0 scale=2.8 iterations=auto period=24 offset=0
key time=40 re=-0.743643887037158704752191506114774 im=0.131825904205311970493132056385139 scale=2e-25 period=160 offset=0.6
```

`re` and `im` are read at full 192-bit precision (up to about 48 digits).
`iterations` can go up to 50 million. Between keys:
- `log(scale)` follows a monotone cubic, so the zoom eases in and out at the
  ends and has no kinks or overshoot.
- The centre moves in step with the zoom, so the next key's centre glides
  smoothly to the middle of the screen.
- Iterations and period change geometrically, and offset changes linearly in
  time.

## Choosing the GPU on dual-GPU laptops

The program exports `NvOptimusEnablement` and
`AmdPowerXpressRequestHighPerformance`, which ask the NVIDIA and AMD drivers
for the discrete GPU. A plain GLFW program on a laptop like the development
machine otherwise gets the Intel chip. `--gpu integrated` clears those hints
before the first context is created, to use or test the integrated GPU.
`--check` and every off-screen mode print which GPU was actually used. A
per-app choice in Windows Settings > System > Display > Graphics overrides all
of this.

## Tests

- `deepzoom_tests` (doctest) covers:
  - double-double and 192-bit arithmetic and lossless text round-trips (45+ digits)
  - the pixel/complex mapping and zoom about the cursor
  - smooth colouring continuity
  - perturbation against exact 192-bit iteration: Mandelbrot to 1e-31,
    Julia to 1e-20, with and without rebasing
  - BLA:
    - its composed steps
    - images with BLA match exact iteration
    - at the 1.2-million-iteration minibrot, BLA matches step-by-step
      iteration and smooth pixels match exact 192-bit iteration to 1/100 pixel
  - the minibrot finder, which recovers the period-8,007 nucleus to 40 digits
    (checked against an independent 80-digit computation), and its size
  - nucleus references, minibrot lines in paths, and the 1e-32 limit
  - palettes
  - zoom path parsing, interpolation and round-trips
  - command-line parsing and PNG output
- `deepzoom --check` (also a CTest test):
  - creates a hidden context and reports the GPU
  - renders seven views and compares every GPU pixel with the CPU running the
    same algorithm, including Seahorse Valley at 1e-31 and the period-8,007
    minibrot at 2.7e-32 with 1.2 million iterations
  - checks the colour pass
- `deepzoom --ui-test` (also a CTest test) drives the window's controls in a
  hidden window and saves screenshots.
- More CTest tests:
  - `--check --no-gpu`
  - `--video` with no ffmpeg on PATH, which must fail with a clear message
  - when ffmpeg is installed, a real 2-second MP4
- The GPU tests can be turned off with `-DDEEPZOOM_GPU_TESTS=OFF`. CI does
  this because GitHub's Windows runners have no usable GPU. CI runs the unit
  tests, `--check --no-gpu` and the GPU-free CTest tests, then checks the
  packed zip from an empty folder (`.github/workflows/build.yml`).

Deep views can't be compared pixel by pixel. Near the set, moving a point by a
millionth of a pixel can change its escape time by hundreds of iterations. So
a pixel counts as correct when its value lies within the range the exact
answer takes over a tiny sub-pixel jitter: 1e-7 px for the double-precision
renderer, 1e-2 px for float.

## Limits

- **Depth: 1e-32.** The GPU iterates pixel differences in 32-bit floats,
  whose exponents end near 1e-38. At 1e-32, samples of a 1440-row
  (720p with 2×2 supersampling) frame are about 7e-36 apart, still about 1,000
  times above that floor. The 192-bit numbers would carry on to about 1e-45.
  Going deeper needs either 64-bit floats on the GPU (slow or missing on
  integrated chips) or floats with a separately stored exponent, which this
  version does not have.
- **Minibrots need a nucleus reference.** BLA works with any reference, but
  around a deep minibrot the automatic reference (a long-lived point in view)
  is much slower and less clean than the nucleus. Use the path's `minibrot`
  line, `--minibrot`, or `--find-minibrot` to get one. The interactive window
  does not look for minibrots by itself.
- **Iterations around a minibrot** are about p times those of the
  corresponding point of the whole set. `--find-minibrot` suggests 150·p.
  Periods up to 4 million are accepted.
- **Float error near the critical point.** A few percent of pixels whose
  orbits pass extremely close to 0 pick up float rounding errors. These
  pixels are always in areas that are already sub-pixel chaos, so on screen it
  looks like ordinary aliasing, which supersampling smooths out.

## Layout

```
src/core/   maths, colouring, paths, options; no OpenGL (deepzoom_core)
src/gfx/    GL loader, GPU context, renderer, shaders (deepzoom_gfx)
src/app/    main, interactive window, --render/--still/--video, --check, --find-minibrot
tests/      unit tests
paths/      example zoom paths
cmake/      dependency fetching, shader embedding
```

## Third-party code

- GLFW 3.4 (zlib licence), including its generated glad OpenGL loader
- stb_image_write 1.16 (public domain / MIT)
- doctest 2.4.11 (MIT), tests only
