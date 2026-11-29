# Electromagnetic Waves Visualized: DSP CAD-like 3D viewer

A real-time viewer for complex I/Q radio signals. It reads raw I/Q samples (from a file or a built-in
simulator), runs them through a windowed FFT, and shows the signal in four synchronized views,
like the projections of a CAD drawing:

| Cell        | View                 | Shows                                                                  |
|-------------|----------------------|------------------------------------------------------------------------|
| `viewFront` | Front: time domain   | In-phase component I(t) of the current block (ImPlot line)             |
| `viewLeft`  | Left: frequency      | Power spectrum in dB, FFT-shifted so DC is in the center               |
| `viewTop`   | Top: waterfall       | Last 100 spectra over time (spectrogram)                               |
| `view3D`    | Isometric 3D         | I/Q helix, or spectrum ridges with an optional "Digital Aurora" effect |

Built with C++17, FFTW3, GLFW + OpenGL 3.2, RmlUi (layout) and Dear ImGui / ImPlot (plots).

## Signal pipeline

One block of N = 1024 samples per frame (60 FPS, V-Sync):

```
read I/Q (live.iq or simulation) --> Hamming window --> FFT (FFTW) --> dB + FFT shift --> roll waterfall
```

All buffers and the FFTW plan are preallocated once at startup; the render loop does not allocate.

## Project structure

```
onboardingProject/
├── onboardingProject.cpp      main(): render loop, the 4 views, 3D camera controls
├── include/                   headers (.hpp), documented with Doxygen
│   ├── signalProcessor.hpp      math/physics: I/Q input, window, FFT, spectrum, waterfall
│   ├── guiEngine.hpp            GLFW window, RmlUi layout, ImGui/ImPlot frame
│   ├── isometricProjection.hpp  3D (frequency, time, magnitude) --> 2D screen, orbit camera
│   ├── iqHelixView.hpp          3D helix of the raw I/Q samples
│   └── auroraRenderer.hpp       Digital Aurora: envelope detector, particles, curtains
├── source/                    implementations (.cpp)
├── library/rmlui/             RmlUi GLFW platform + GL3 renderer backends
├── index.rml, auroraStyle.rcss  RmlUi layout and style (control panel + 4 grid cells)
├── fonts/                     Lato-Regular.ttf
├── data/live.iq               sample I/Q recording (float32 interleaved I, Q, I, Q, ...)
├── pythonScript/              generateLiveIQ.py: creates data/live.iq
├── tests/unit/                GoogleTest unit tests
├── CMakeLists.txt
└── vcpkg.json                 dependencies (manifest mode)
```

## Prerequisites

- CMake 3.21 or newer
- A C++17 compiler (Clang / Apple Clang, GCC or MSVC)
- [vcpkg](https://github.com/microsoft/vcpkg) with the `VCPKG_ROOT` environment variable set
- A GPU and driver with OpenGL 3.2 core profile support
- Optional: Python 3.13+ and [uv](https://docs.astral.sh/uv/), to regenerate `data/live.iq`

The dependencies (`fftw3`, `glfw3`, `imgui[glfw-binding,opengl3-binding]`, `implot`, `rmlui[freetype]`)
are listed in `vcpkg.json`. vcpkg installs them automatically the first time CMake configures.
GoogleTest is downloaded by CMake (`FetchContent`).

## Build and run

```bash
cmake -S . -B build
cmake --build build
./build/onboardingProject
```

Asset paths (`index.rml`, fonts) are compiled in as absolute paths (`ASSET_DIR`), so the program
can be started from any directory.

## Controls

| Control                              | Action                                                      |
|--------------------------------------|-------------------------------------------------------------|
| **Simulate noise** button            | Use the built-in signal generator (carrier + noise)         |
| **Folder: /data/live.iq** button     | Play back `data/live.iq` (loops at the end of the file)     |
| **Spectrum** checkbox (3D view)      | Off: I/Q helix. On: spectrum ridges over time               |
| **Aurora** checkbox (3D view)        | Digital Aurora effect on the spectrum ridges                |
| **Samples** slider (3D view, helix)  | Number of samples in the helix (16 to 1024)                 |
| Drag with the left mouse button      | Rotate the 3D camera (yaw / pitch)                          |
| Double-click in the 3D view          | Reset the camera to the true isometric view                 |

If `data/live.iq` is missing or unreadable, the viewer falls back to the simulator, so it never crashes on bad input.

## I/Q data file

`data/live.iq` is raw binary: 32-bit floats, interleaved `I0, Q0, I1, Q1, ...` (the usual SDR / SigMF layout).
The included recording is 5 seconds at 1 MHz sample rate:

- a 200 kHz carrier with white Gaussian noise (sigma 0.1 on I and Q)
- a strong jammer at -300 kHz (amplitude 4.0) from 1.5 s to 3.5 s

To regenerate it:

```bash
cd pythonScript
uv run generateLiveIQ.py     # writes ../data/live.iq
```

Run it from inside `pythonScript/`, because the output path is relative.

## Tests

```bash
cmake --build build --target unitTests
ctest --test-dir build --output-on-failure
```

| Test                                                  | Checks                                              |
|-------------------------------------------------------|-----------------------------------------------------|
| `SignalProcessorTest.SimulatedCarrierLandsInExactShiftedBin` | Simulated carrier appears in the correct FFT bin |
| `SignalProcessor.NegativeToneFromFileLandsLeftOfDc`   | A negative frequency from a file lands left of DC   |
| `SignalProcessorTest.DcSignalLandsInCenterBin`        | A DC signal lands in the center bin after FFT shift |
| `IqHelixViewTest.SampleCountIsClampedToValidRange`    | Helix sample count is clamped to [2, buffer size]   |

## Code documentation

Public APIs in `include/` are documented with Doxygen (`@brief`, `@param`, `@return`, `@throws`, `@par Usage`).
To generate HTML:

```bash
doxygen -g                      # creates a Doxyfile once
# in the Doxyfile set: INPUT = include   RECURSIVE = YES   EXTRACT_PRIVATE = NO
doxygen
open html/index.html
```

## TODO

- [ ] **Code documentation for `AuroraRenderer`** (`include/auroraRenderer.hpp`): it only has `//` comments so far.
      Add Doxygen blocks for:
  - [ ] `struct AuroraParticle` (change the field comments to `///<`)
  - [ ] `class AuroraRenderer` (class overview: envelope detector --> spawner --> curtains)
  - [ ] constructor `AuroraRenderer(int, int, size_t)`
  - [ ] `update()`
  - [ ] `sortIntoBuckets()`
  - [ ] `drawBucket()`
  - [ ] private helpers (`updateEnvelope`, `spawnParticles`, `moveParticles`, `drawParticle`): one-line `///` each
