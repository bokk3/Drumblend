# DrumBlend

A multi-mic drum sampler plug-in built with JUCE. Users import their own drum recordings, where every hit was captured by several microphones at several velocities. They then play them per MIDI note and blend the microphones freely (100 % condenser, 50/50 ribbon + dynamic, …), with the phase relationships between the mics kept intact.

*Working title. Product name, company and plug-in codes are placeholders until branding is decided (see `docs/DECISIONS.md` D-0005).*

| | |
|---|---|
| Formats | VST3 (Windows x64, macOS Universal), AU v2 (macOS — required for Logic Pro), Standalone |
| Target hosts | Logic Pro, FL Studio (Windows + macOS) |
| Framework | JUCE 9.0.6, C++20, CMake |
| Specification | [`SPEC.md`](SPEC.md) |

## Status

| Milestone | State | What it contains |
|---|---|---|
| M0 Skeleton | ✅ done | Plug-in shell (silent), 313 automatable parameters, 16 outputs, state save/restore, CI workflow |
| M1 Import core | ✅ done | Complete import pipeline + `drumblend-import` CLI: naming detection, mic and velocity-layer configuration, 18 checks with phase-safe fixes, calibration, transactional library writer |
| M2 Core engine | ✅ done | Sample-locked multi-mic playback, Direct/Hermite/sinc interpolation, velocity layers and curves, round robins, envelope, choke groups, polyphony and voice stealing, sample-accurate MIDI, debug UI to load sounds onto pads and play them |
| M3 Blend & phase | ✅ done | Linked / Free blend, blend laws incl. loudness-compensated Smart blend, per-layer mic blends, polarity per mic and per pad, As recorded / Library / Custom alignment, auto-align on the loaded audio, Tight timing, velocity-layer crossfade |
| M4 Mixer engine | ✅ done (awaiting CI and the Logic / FL multi-out check) | Pad channels with pan, width and balance, mic VCAs, solo/mute matrix with click-free fades, master on Main, peak/RMS/correlation metering, 16 stereo outputs with fallback to Main |
| M5 GUI | ✅ done (awaiting CI and the Logic / FL GUI check) | Design system, header and status bar, Kit view with Velocity × Mic map and blend pad, Mixer view, Align view, Browser with previews, Settings (per-machine file), resizing and 75–200 % scaling |
| M6 State & workflow | ✅ done (awaiting CI and the host checks) | Full state save/restore with migrations, kit / mix / blend presets and starter kits, undo/redo, MIDI learn, missing-library relink |
| M5b Import Wizard & libraries | ✅ done, with gaps in D-0054 (awaiting CI and the hallway test) | Eight-step wizard with auto-detect and quick path, library registry and manager, live updates across instances, damaged-file and naming robustness |
| M7–M8 | planned | Memory, release |

The macOS build, AU validation (auval) and pluginval pass in CI. Not verified yet: Logic and FL Studio by hand, and imports of real client recordings. See [`docs/HOST_TESTS.md`](docs/HOST_TESTS.md).

**Playing your own library today:** import it with `drumblend-import`, load DrumBlend in the DAW, click *Open library...* and pick the library folder, select a pad, double-click a sound. Pads play on MIDI notes 36–51 (C1–D#2 in Logic, C3–D#4 in FL Studio) or by clicking them (higher click = louder). The debug window also sets level, tune, start, attack, decay, the mic blend (Linked or Free, blend law), polarity per mic, choke / trigger / round-robin / alignment, Tight timing and the layer crossfade per pad, and runs auto-align. Per pad it also sets the output (Main or Aux 2–16), pan, width, mute and solo, and shows the pad and master meters as text. To use the aux outputs, pick *Multi Output (16x Stereo)* when inserting DrumBlend in Logic, or enable the outputs in FL Studio's wrapper (*Processing* tab); a pad routed to an aux the host has not enabled plays on Main.

## Documentation

| Document | For |
|---|---|
| [`SPEC.md`](SPEC.md) | The full product and build specification (requirements with IDs like `IMP-04`, `QA-02`) |
| [`docs/IMPORT.md`](docs/IMPORT.md) | How importing works: naming patterns, mics, velocity layers, every check and fix, profiles, output |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Code structure, build targets, data flow, threading, tests |
| [`docs/SCREENSHOTS.md`](docs/SCREENSHOTS.md) | Every view of the editor, rendered by the test suite |
| [`docs/DECISIONS.md`](docs/DECISIONS.md) | Decisions taken where the spec was silent or had to change |
| [`docs/HOST_TESTS.md`](docs/HOST_TESTS.md) | Manual DAW test checklist and log |

## Quick start

```
git clone --recurse-submodules <repo-url> drumblend
cd drumblend
cmake -S . -B build -G "Visual Studio 18 2026" -A x64      # macOS: -G Xcode
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Then try the importer on a synthetic library (no recordings needed):

```
build\drumblend-import_artefacts\Release\drumblend-import.exe demo demo-src
build\drumblend-import_artefacts\Release\drumblend-import.exe import demo-src --out demo-lib
```

Open `demo-lib/import-report.html` to see what was measured.

## Requirements

| | Windows | macOS |
|---|---|---|
| Compiler | Visual Studio 2022 or 2026 (Desktop C++ workload) | Xcode 15+ |
| CMake | 3.25+ | 3.25+ |
| Git | with submodules | with submodules |

JUCE 9.0.6 and Catch2 v3.16.1 are pinned as shallow submodules in `external/`. In an existing clone: `git submodule update --init --depth 1`.

## Building

| Target | Output (`build/…_artefacts/Release/`) |
|---|---|
| `DrumBlend_VST3`, `DrumBlend_AU`, `DrumBlend_Standalone` | `DrumBlend_artefacts/Release/{VST3,AU,Standalone}` (AU on macOS only) |
| `drumblend-import` | `drumblend-import_artefacts/Release/drumblend-import(.exe)` |
| `DrumBlendTests` | `DrumBlendTests_artefacts/Release/DrumBlendTests(.exe)` |

macOS builds are Universal (arm64 + x86_64), minimum macOS 11. Windows builds use the static CRT, so no Visual C++ redistributable is needed.

CMake options:

| Option | Default | Meaning |
|---|---|---|
| `DRUMBLEND_COPY_PLUGIN` | `OFF` | Copy the plug-ins into a plug-in folder after each build |
| `DRUMBLEND_VST3_COPY_DIR` | (system folder) | Where the VST3 is copied |
| `DRUMBLEND_BUILD_TESTS` | `ON` | Build the Catch2 tests |
| `DRUMBLEND_LTO` | `ON` | Link-time optimisation of the plug-in in Release builds (slow links; CI turns it off except for release tags) |

On Windows the system VST3 folder needs admin rights. For local testing, copy to a per-user folder and add it to the DAW's plug-in search paths (FL Studio: *Options → Manage plugins → Plugin search paths*):

```
cmake -S . -B build -DDRUMBLEND_COPY_PLUGIN=ON -DDRUMBLEND_VST3_COPY_DIR="%LOCALAPPDATA%/Programs/Common/VST3"
```

## Importing recordings

The plug-in ships without samples: every user imports their own recordings with the Import Wizard (Browser → *Import…*, or drop a folder onto the window). The same pipeline runs from the command line:

```
# 1. Recognise the naming, suggest the mics, write an editable profile
drumblend-import detect "D:\Recordings\Session A" --write-profile sessionA.dbimport

# 2. Dry run: every check and measurement, nothing written
drumblend-import validate "D:\Recordings\Session A" --profile sessionA.dbimport --report report.html

# 3. Import (reference the originals in place, or --mode consolidate [--sample-rate 48000])
drumblend-import import "D:\Recordings\Session A" --out "D:\DrumBlend Libraries\Session A" --profile sessionA.dbimport
```

Source files are never modified. Errors need an explicit decision (`--fix QA-02=resync`, a `"fixes"` entry in the profile, or `--apply-recommended all`); warnings get their recommended fix automatically. Full guide: [`docs/IMPORT.md`](docs/IMPORT.md).

## Tests and CI

```
ctest --test-dir build -C Release --output-on-failure
```

71 test cases cover parameters, bus layouts, state, manifests, analysis DSP, naming patterns, mic/layer setup, the import pipeline end to end (T-IMP-0…8), the engine (T-NULL-1, T-BLOCK-1, T-MIDI-1, T-RR-1, T-CLICK-1, T-RT-1, alignment, velocity, round robins, interpolation, snapshot reclamation) and blend & phase (T-NULL-2, T-POL-1, T-ALIGN-1/2, T-SMART-1, blend laws, auto-align, Tight timing, layer overrides and crossfade). The full run takes a few minutes. A CPU benchmark is available as a hidden test: `DrumBlendTests "[.benchmark]"`.

CI (`.github/workflows/build.yml`) builds Windows and macOS, runs the tests, pluginval (strictness 10) and auval, checks formatting with clang-format 21.1.8, and uploads the plug-ins and the CLI as artefacts. Pushes and pull requests build quickly: Ninja + ccache, the runner's own architecture only (arm64 on macOS), no LTO. Release tags (`v*`) build what ships: Universal macOS binaries with LTO (D-0024).

## Code style

- Formatting: `.clang-format` (JUCE-like, Allman braces, 120 columns). CI fails on unformatted code.
- Warnings are errors in our own sources (`/W4 /WX` on MSVC, JUCE's recommended clang warnings + `-Werror` on macOS), not in JUCE.
- Real-time rules for the audio thread: SPEC §15.1.
- Decisions that deviate from or add to the spec go into `docs/DECISIONS.md`.

## Repository layout

```
source/
  PluginProcessor, PluginEditor, PluginEntry   plug-in shell
  state/        automatable parameters, kit state (KitManager), settings file, previews
  engine/       playback: sample data, interpolation, velocity, voices, kit snapshots, DrumEngine
  gui/          editor views, controls, meters, LookAndFeel, design tokens (Theme.h), strings (Strings.h)
  library/      library model, JSON manifests, safe names
  dsp/          offline analysis DSP: loudness, onset, lag estimation, resampler
  import/       import pipeline (scan, map, mics, layers, analysis, checks, writer, report, demo generator)
  util/         small helpers
tools/drumblend-import/   command-line importer
tests/          Catch2 tests
docs/           guides and decision log
external/       JUCE, Catch2 (submodules)
cmake/          version from git tags
```
