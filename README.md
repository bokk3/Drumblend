# DrumBlend

Multi-mic drum sampler (VST3 + AU + Standalone) built with JUCE. Working title; see `SPEC.md` for the full specification and `docs/DECISIONS.md` for decisions taken during the build.

## Requirements

| | Windows | macOS |
|---|---|---|
| Compiler | Visual Studio 2022 or 2026 (Desktop C++ workload) | Xcode 15+ |
| CMake | 3.25+ | 3.25+ |
| Git | with submodules | with submodules |

## Getting the code

```
git clone --recurse-submodules <repo-url> drumblend
# or, in an existing clone:
git submodule update --init --depth 1
```

JUCE 9.0.6 and Catch2 v3.16.1 are pinned as submodules in `external/`.

## Build

Windows (Visual Studio 2026):

```
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel
```

macOS (Universal arm64 + x86_64):

```
cmake -S . -B build -G Xcode
cmake --build build --config Release --parallel
```

Artefacts land in `build/DrumBlend_artefacts/Release/{VST3,AU,Standalone}`.

To copy the plug-ins into the plug-in folders after each build, configure with `-DDRUMBLEND_COPY_PLUGIN=ON`. On Windows the system VST3 folder needs admin rights; use a user-writable folder instead and add it to the DAW's plug-in search paths (FL Studio: *Options → Manage plugins → Plugin search paths*):

```
cmake -S . -B build -DDRUMBLEND_COPY_PLUGIN=ON -DDRUMBLEND_VST3_COPY_DIR="%LOCALAPPDATA%/Programs/Common/VST3"
```

## Importing a library (command line)

The import pipeline (SPEC §6.5–6.13) is available as `drumblend-import` (`build/drumblend-import_artefacts/Release/`). The Import Wizard in the plug-in (M5b) uses the same code.

```
# 1. Let it recognise the naming and suggest the microphones; writes an editable profile
drumblend-import detect "D:\Recordings\Session A" --write-profile sessionA.dbimport

# 2. Dry run: all checks and measurements, nothing written; open the HTML report
drumblend-import validate "D:\Recordings\Session A" --profile sessionA.dbimport --report report.html

# 3. Import (reference in place, or --mode consolidate [--sample-rate 48000])
drumblend-import import "D:\Recordings\Session A" --out "D:\DrumBlend Libraries\Session A" --profile sessionA.dbimport
```

Errors (e.g. QA-02 "timing between the mics changes from hit to hit") always need a decision: `--fix QA-02=resync`, a `"fixes"` entry in the profile, or `--apply-recommended all`. Warnings get their recommended fix automatically. Every check and every fix is listed in `import-report.html` inside the library.

Try it without real recordings: `drumblend-import demo <folder> [--break individually-trimmed]` writes a synthetic multi-mic library, optionally with one deliberate editing mistake (see `--help` for the list).

## Tests

```
ctest --test-dir build -C Release --output-on-failure
```

CI (`.github/workflows/build.yml`) builds Windows + macOS, runs the unit tests, pluginval (strictness 10) and auval.

## Layout

```
source/          product code (processor, editor, state, later engine/library/import)
tests/           Catch2 unit tests
docs/            DECISIONS.md, HOST_TESTS.md
external/        JUCE, Catch2 (submodules)
cmake/           helper scripts
```
