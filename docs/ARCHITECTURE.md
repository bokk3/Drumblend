# Architecture

How the code is organised today (M0 + M1). The target architecture for the engine, mixer and GUI is in `SPEC.md` §7–§15.

## Build targets

```
drumblend_library  (INTERFACE)   library/ dsp/ import/        JUCE: audio_formats, cryptography, graphics
        ▲
drumblend_core     (INTERFACE)   PluginProcessor, PluginEditor, state/   + JUCE: audio_utils, dsp
        ▲                                   ▲
DrumBlend (VST3 / AU / Standalone)     DrumBlendTests (Catch2)

drumblend-import (console app) ──► drumblend_library
```

- Product code lives in **INTERFACE libraries**, so every executable compiles it in its own JUCE context (D-0002). The CLI gets no plug-in or GUI code.
- `source/PluginEntry.cpp` (`createPluginFilter`) is the only plug-in-only file. Product code never uses `JucePlugin_*` macros; identity comes from the generated `BuildInfo.h` (`build/generated/`).
- The JUCE configuration (`DRUMBLEND_JUCE_DEFINITIONS` in `CMakeLists.txt`) is identical for all targets. Only the WAV, AIFF and FLAC decoders are compiled in (D-0008).
- Our sources compile with warnings as errors; JUCE does not (`drumblend_strict_warnings`).
- The version comes from the latest `vX.Y.Z` git tag (`cmake/GitVersion.cmake`). Without one it is `0.1.0-dev+<hash>`.

## Plug-in shell (M0)

| File | Role |
|---|---|
| `PluginProcessor` | Buses (stereo main + 15 stereo aux, disabled by default), MIDI in, silent `processBlock`, versioned state (`DrumBlendState` → `Parameters` + `Editor`) |
| `state/Parameters` | The 313 automatable parameters of SPEC Appendix A. IDs, order and version hint 1 are frozen (P-6). Includes the fader taper (D-0004) |
| `PluginEditor` | Placeholder window; restores and remembers its size |
| `gui/Theme.h` | Design tokens (SPEC §14.2) |

## Library model (`source/library/`)

| File | Role |
|---|---|
| `LibraryModel` | Plain structs: `LibraryDefinition` (library.json), `SoundDefinition` → `LayerDefinition` → `HitDefinition` (sound.json), `LibraryIndexData` (index.json) |
| `ManifestJson` | JSON mapping. Fixed key order, rounded numbers and LF line endings make it deterministic. Rejects newer schemas, ignores unknown fields, writes atomically. `applyOverrides` applies user overrides by path |
| `SafeNames` | Safe IDs and file names; portability checks (QA-17) |

Sample positions in the manifests are in **file samples**. `alignSamples` and `corrections.startOffset` are start offsets: positive means "skip samples" (LIB-05, LIB-16).

## Analysis DSP (`source/dsp/`)

Offline only. None of this runs on the audio thread.

| File | Role |
|---|---|
| `AnalysisDsp` | RBJ biquads, zero-phase `filtfilt`, BS.1770 K-weighting at any sample rate, K-weighted loudness, onset detection, peak level |
| `LagEstimator` | Inter-mic lag and polarity: normalised cross-correlation for the integer peak, then a symmetric tapered refinement with band-limited (windowed-sinc) interpolation for the sub-sample part |
| `OfflineResampler` | Kaiser-windowed sinc, centred kernel (zero group delay), cutoff scaled for downsampling |

## Import pipeline (`source/import/`)

```
runImport (Importer)
  scanFolder + readHeader        SourceScanner     Source
  TokenPattern / detectPatterns  TokenPattern, PatternDetector   Map
  suggestMicSetup                MicSetup          Mics
  buildPlan                      ImportPlan        Layers   (sounds -> layers -> hits -> mic files)
  analyseHit  (thread pool)      HitAnalyzer       measure each hit group once
  assignLayersByLoudness         ImportPlan        (loudness mode)
  runLibraryChecks               ImportAnalysis    QA-05/13/14/16/17
  chooseReferenceMic             ImportAnalysis
  analyseSound  (per sound)      ImportAnalysis    other checks + fixes, calibration -> SoundDefinition
  renderHtml/CsvReport           ImportReport
  writeLibrary                   LibraryWriter     reference paths or consolidation, transactional swap
```

| File | Role |
|---|---|
| `ImportTypes` | `Issue`, the check catalogue with plain-language texts, `SourceFile`, progress |
| `ImportProfile` | All choices of an import (`.dbimport`) |
| `LayerSetup` | Layer token parsing, loudness clustering, velocity ranges |
| `ImportAnalysis` | `IssueLog` decides each issue's action (profile choice > recommended per `applyRecommended`). Contains all checks, the fixes and the calibration |
| `DemoLibrary` | Synthetic multi-mic recordings with exact ground truth and one breakage per check (tests and `drumblend-import demo`) |

Design rules:

- **One decode per hit group.** All mic files of one hit are decoded together, measured, and released, so memory stays bounded whatever the library size (IMP-06).
- **Fixes are metadata.** Per-hit start offsets, polarity, DC, gains, trims and fades go into the manifest. No fix ever filters an individual mic (IMP-10).
- **Lags are measured against a per-hit measurement reference**, then rebased to the library reference mic. Hits without the reference are shifted by the median lag of their own reference.
- **Deterministic**: jobs write into pre-sized slots and everything is aggregated in a fixed order, so the thread count doesn't change the result (T-IMP-5).
- **Incremental**: a sound whose source files (path, size, mtime) are unchanged is copied from the previous manifest without measuring.

## Threading

| Where | Threads |
|---|---|
| Import measurement | `juce::ThreadPool`, cores − 2 by default, low priority, one job per hit group, cancellable via `std::atomic<bool>` |
| Everything else in the import | The calling thread (CLI main thread; later the wizard's worker thread) |
| Audio thread | `processBlock` only. No import code, no allocation, no locks (SPEC §15.1) |

## Tests (`tests/`)

| File | Covers |
|---|---|
| `ParametersTests`, `ProcessorTests` | Parameter set and IDs, fader taper, bus layouts, block sizes, state round trip, corrupt state, editor lifecycle |
| `ManifestTests` | JSON round trip, schema handling, overrides, atomic files, safe names |
| `DspTests` | Loudness vs BS.1770, onset, lag precision and polarity, resampler timing and quality |
| `MappingTests` | Patterns, mic suggestions and validation, layer tokens, clustering, velocity ranges, naming auto-detection |
| `ImportTests` | T-IMP-0…8 end to end on the demo generator: clean import, mapping, loudness layers, re-sync, consolidation, determinism, every check, incremental re-import, crash recovery |

`JuceTestEnvironment.cpp` gives each test run a JUCE message manager. `TestSupport.h` has a temp-folder helper and Catch2 printing for `juce::String`.

Test names must stay ASCII: ctest passes them to Catch2 as filters, and non-ASCII characters get mangled on Windows.

## Checking clang warnings on Windows

The macOS CI compiles with clang, JUCE's recommended warnings and `-Werror`. Before pushing, you can approximate that on Windows with clang-tidy (`pip install clang-tidy ninja`). Configure a Ninja build from a "x64 Native Tools" prompt to get `compile_commands.json`, then run:

```
cmake -S . -B build-tidy -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
clang-tidy -p build-tidy --checks=-*,clang-diagnostic-*,bugprone-copy-constructor-init ^
  --extra-arg=-Wno-error --extra-arg=-Wconversion --extra-arg=-Wsign-conversion ^
  --extra-arg=-Wshadow-all --extra-arg=-Wfloat-equal --extra-arg=-Wswitch-enum source/import/Importer.cpp
```

Through clang-cl, `/W4` also enables `-Weverything` categories that JUCE doesn't use (padded, double-promotion, c++98-compat, …). Only look at the categories JUCE enables.
