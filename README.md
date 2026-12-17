# Electromagnetic Waves Visualized: DSP CAD-like 3D viewer

![Simulator mode: a clean 20 kHz sine in the time view, one spectral peak just right of DC, a single vertical line in the waterfall, and the I/Q helix winding about two and a half turns over 128 samples](./docs/images/IQ-SimulationWave.png)
*Simulator ("Simulate noise"): a 20 kHz carrier with light noise. A complex sine is a circle in the I/Q plane, so spread over time it becomes a helix. The blue and orange curves are its CAD shadows I(t) on the floor and Q(t) on the side wall.*

![File playback before the jammer: a dense 200 kHz carrier in the time view, a single spectral peak at +0.2 MHz, and a tightly wound I/Q helix with about five samples per turn](./docs/images/IQ-helix.png)
*Playback of `data/live.iq` (calm part): a 200 kHz carrier at 1 MHz sample rate. Only 5 samples per turn, so the helix shows up as a polygon. White dots mark the real samples.*

![File playback during the jammer: the time view saturates, a second strong peak appears at -0.3 MHz, the waterfall shows a new vertical band, and the helix scale jumps from 1.33 V to 5.71 V](./docs/images/IQ-helixJammerHits.png)
*The jammer hits (1.5 s to 3.5 s in the file): a -300 kHz tone with 4x the carrier's amplitude. The second peak sits left of DC, which you can only see with complex I/Q data. The helix auto-scales from ±1.33 V to ±5.71 V.*

![3D spectrum view with Aurora enabled: spectrum ridges over time, with a calm green aurora line along the 200 kHz carrier](./docs/images/IQ-spectrumWithAurora.png)
*Spectrum + Aurora: each FFT block is one ridge in the 3D view. The Digital Aurora follows the strongest frequencies; when the signal is calm it is a thin green line along the carrier.*

![3D spectrum view with Aurora during the jammer: a bright yellow-white aurora curtain rises along the jammer frequency](./docs/images/IQ-spectrumWithAuroraJammerHits.png)
*Spectrum + Aurora while the jammer is active: the envelope detector spots the jump in power, and the aurora flares into a bright yellow-white curtain along the jammer frequency.*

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

Every frame (60 FPS, V-Sync), all whole blocks of N = 1024 samples that arrived since the last frame are
processed. At 1 MHz that is about 16 667 samples per frame, so 16 blocks; the remaining samples are skipped.
The file therefore plays back in real time, whatever the frame rate.

```
per block:  read I/Q (live.iq or simulation) --> Hamming window --> FFT (FFTW) --> FFT shift --> |X|^2 (linear power)

per frame:  average power over the blocks --> dB --> spectrum (average)
            max power over the blocks     --> dB --> spectrum (peak hold) --> roll waterfall (row 0 = newest peak)
            last block                           --> time view
```

- **Average** (Bartlett's method, i.e. Welch with 0 % overlap) smooths the noise floor. It is averaged in linear
  power and converted to dB once, because averaging dB values would bias the result low.
- **Peak hold** keeps the strongest value per bin within the frame. The waterfall shows this peak, so a short pulse
  (~1 ms) that lands between two frames is still visible.
- If `live.iq` is missing or unreadable, one simulated block (a 200 kHz carrier plus noise) is used instead,
  so the app never crashes.

All buffers and the FFTW plan are preallocated once at startup; after the first frames, the render loop
does not allocate (scratch buffers are reused, not recreated every frame).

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
│   ├── spectrumRidgeView.hpp    3D spectrum ridges over time, axes, Aurora drawn between the ridges
├── source/                    implementations (.cpp)
├── library/rmlui/             RmlUi GLFW platform + GL3 renderer backends
├── index.rml, auroraStyle.rcss  RmlUi layout and style (control panel + 4 grid cells)
├── fonts/                     Lato-Regular.ttf
├── data/live.iq               generated I/Q data (not in git, created by pythonScript/), float32 interleaved I, Q, I, Q, ...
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
- Python 3.13+ and [uv](https://docs.astral.sh/uv/), to generate `data/live.iq` (optional, see Build and run)

The dependencies (`fftw3`, `glfw3`, `imgui[glfw-binding,opengl3-binding]`, `implot`, `rmlui[freetype]`)
are listed in `vcpkg.json`. vcpkg installs them automatically the first time CMake configures.
GoogleTest is downloaded by CMake (`FetchContent`).

## Build and run

1. Generate the I/Q data file (`data/live.iq` is not in git, see [I/Q data file](#iq-data-file)):

   ```bash
   cd pythonScript
   uv run generateLiveIQ.py     # writes ../data/live.iq (~38 MB)
   cd ..
   ```

2. Build and run:

   ```bash
   cmake -S . -B build
   cmake --build build
   ./build/onboardingProject
   ```

All asset paths (`index.rml`, fonts and `data/live.iq`) are compiled in as absolute paths (`ASSET_DIR`),
so the program can be started from any directory. Step 1 is optional: without `data/live.iq` the viewer
runs on the built-in simulator.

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
It is generated by `pythonScript/generateLiveIQ.py` and ignored by git (`/data/*.iq` in `.gitignore`),
because a 38 MB binary file does not belong in the repository history.

The generated signal is 5 seconds at 1 MHz sample rate:

- a 200 kHz carrier with white Gaussian noise (sigma 0.1 on I and Q)
- a strong jammer at -300 kHz (amplitude 4.0) from 1.5 s to 3.5 s

Run the script from inside `pythonScript/`, because the output path `../data/live.iq` is relative.

## Tests

```bash
cmake --build build --target unitTests
ctest --test-dir build --output-on-failure
```

The tests use small, synthetic I/Q files written to a temp directory, so every expected bin and value is exact.

| Test                                                                   | Checks                                                                                  |
|------------------------------------------------------------------------|-----------------------------------------------------------------------------------------|
| `SignalProcessorTest.SimulatedCarrierLandsInExactShiftedBin`           | Simulated carrier appears in the correct FFT bin, clearly above the noise floor         |
| `SignalProcessorTest.NegativeToneFromFileLandsLeftOfDc`                | A negative frequency from a file lands left of DC; the newest peak spectrum is waterfall row 0 |
| `SignalProcessorTest.DcSignalLandsInCenterBin`                         | A DC signal (0 Hz) lands in the center bin after FFT shift                              |
| `SignalProcessorTest.PlaybackAdvancesByElapsedTime`                    | Real-time playback: elapsed time decides how many whole blocks are read, and from where |
| `SignalProcessorTest.ShortPulseIsVisibleInPeakHoldButNotInSampleMode`  | A ~1 ms pulse in 1 of 16 blocks shows in peak hold, is 12 dB lower in the average, and is missed by one-block-per-frame |
| `IqHelixViewTest.SampleCountIsClampedToValidRange`                     | Helix sample count is clamped to [2, buffer size]                                       |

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

### Code documentation

- [ ] **`AuroraRenderer`** (`include/auroraRenderer.hpp`) only has `//` comments so far. Add Doxygen blocks for:
  - [ ] `struct AuroraParticle` (change the field comments to `///<`)
  - [ ] `class AuroraRenderer` (overview: envelope detector --> spawner --> curtains, drawn between the ridges)
  - [ ] constructor `AuroraRenderer(int, int, size_t)`
  - [ ] `update()`, `sortIntoBuckets()`, `drawBucket()`
  - [ ] private helpers (`updateEnvelope`, `spawnParticles`, `moveParticles`, `drawParticle`): one-line `///` each
- [ ] Add a `Doxyfile` to the repo, so `doxygen` works without the manual setup above

### Known issues

- [ ] **Missing layout crashes at startup:** `GuiEngine::initialize()` does not check `LoadDocument()` / `GetElementById()`
      for `nullptr`, so a missing `index.rml` or a renamed button id crashes instead of returning `false`.
      `placeInCell()` has the same problem with a wrong cell id.
- [ ] **Aurora misses short pulses:** the envelope detector uses only the newest block of a frame, while the
      waterfall shows the peak over all blocks. A ~1 ms pulse can show in the waterfall but not trigger the Aurora.
- [ ] **Simulator noise is uniform, not Gaussian:** `generateSimulatedSignal()` uses `rand()` (uniform ±0.1),
      while the comment and `generateLiveIQ.py` say white Gaussian noise. Use `std::normal_distribution`.
- [ ] **Spectrum y-axis label:** "Effect (dB)" should be "Power (dB)".
- [ ] **Reproducible test data:** `generateLiveIQ.py` has no random seed, so every run creates a slightly different file.

### Ideas

- [ ] `OrbitCamera` struct for the 3D view input (drag to rotate, double-click to reset), to make `main` shorter
- [ ] Spectrum ridge colors from a sequential colormap (e.g. Plasma) instead of the default "Deep"
