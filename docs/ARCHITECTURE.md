# Architecture

How the code is organised today (M0–M2). The target architecture for the engine, mixer and GUI is in `SPEC.md` §7–§15.

## Build targets

```
drumblend_library  (INTERFACE)   library/ dsp/ import/        JUCE: audio_formats, cryptography, graphics
        ▲
drumblend_core     (INTERFACE)   PluginProcessor, PluginEditor, state/, engine/, gui/   + JUCE: audio_utils, dsp
        ▲                                   ▲
DrumBlend (VST3 / AU / Standalone)     DrumBlendTests (Catch2)

drumblend-import (console app) ──► drumblend_library
```

- Product code lives in **INTERFACE libraries**, so every executable compiles it in its own JUCE context (D-0002). The CLI gets no plug-in or GUI code.
- `source/PluginEntry.cpp` (`createPluginFilter`) is the only plug-in-only file. Product code never uses `JucePlugin_*` macros; identity comes from the generated `BuildInfo.h` (`build/generated/`).
- The JUCE configuration (`DRUMBLEND_JUCE_DEFINITIONS` in `CMakeLists.txt`) is identical for all targets. Only the WAV, AIFF and FLAC decoders are compiled in (D-0008).
- Our sources compile with warnings as errors; JUCE does not (`drumblend_strict_warnings`).
- The version comes from the latest `vX.Y.Z` git tag (`cmake/GitVersion.cmake`). Without one it is `0.1.0-dev+<hash>`.

## Plug-in

| File | Role |
|---|---|
| `PluginProcessor` | Buses (stereo main + 15 stereo aux, disabled by default), owns the snapshot store, `KitManager` and `DrumEngine`. `processBlock` reads the transport, waits for pending loads in offline renders (ST-09) and lets the engine render the main bus. State: `DrumBlendState` → `Parameters` + `Kit` + `Editor` |
| `state/Parameters` | The 313 automatable parameters of SPEC Appendix A. IDs, order and version hint 1 are frozen (P-6). Includes the fader taper (D-0004) |
| `state/KitManager` | The kit on the non-audio side (below) |
| `PluginEditor` + `gui/DebugKitView` | M2 debug window: open a library, put sounds on pads, play pads, edit the selected pad. Replaced in M5 |
| `gui/Theme.h` | Design tokens (SPEC §14.2) |

## Playback engine (`source/engine/`, M2–M3)

```
GUI / host state ──► KitManager ──(loader threads)──► SoundData (RAM, padded float buffers)
                         │
                         └─ builds an immutable KitSnapshot ──► SnapshotStore ──acquire()──► DrumEngine (audio thread)
                                                                     ▲                           │
                                     collectGarbage() at 4 Hz ───────┘              Voice pool ──┴─► main output
```

| File | Role |
|---|---|
| `SoundData` | Decoded sound: per layer, per round robin, per mic a padded buffer (64 zeros each side) plus the import's per-hit corrections; calibration per mic. `activeVoices` counts voices playing it |
| `KitSnapshot` | Everything the audio thread needs except automatable parameters: per pad the sound, MIDI notes, velocity map, round-robin / trigger / alignment mode and custom offsets, blend mode and law, per-layer blend overrides, user polarity per mic, the re-measured covariance (MIX-07), Tight timing, polyphony, choke group and times, sound-mic → kit-slot map. `SnapshotStore` publishes it with an atomic pointer and frees old snapshots and sounds only when the audio thread no longer uses them (ENG-29/30) |
| `Velocity` | Velocity curve, zones with disabled and locked layers, intra-layer and extra range gain (VEL-01..08), all precomputed into 128-entry tables. `RoundRobin`: cycle, random without repeat, off; seeded xorshift (VEL-09..11) |
| `Interpolator` | Direct copy (bit-exact), Hermite, and Kaiser sinc (16/32/64 taps, 512 phases, 9 cutoffs) centred on the read position. At unity speed a fractional mic offset uses one kernel per block |
| `Voice` | One hit group: one read position for all mics (P-1), per-mic start offsets (corrections + alignment, PH-04/10) and constant gains (velocity × trim × polarity × correction), one envelope (attack, hold, decay, release, end fade) and one fade for steal/choke/all-sound-off (ENG-18) |
| `Blend` | Blend math (§9): Linked normalisation, Free faders, the four laws, Smart gain `g(w)` with the user polarity folded into the covariance, and the Linked drag rule (MIX-05). Real-time safe |
| `PhaseAnalysis` | Non-real-time, on the audio in RAM: auto-align (§10.5: band-passed cross-correlation or onsets, median over the round robins, polarity, confidence) and the covariance re-measurement for Smart (MIX-07) |
| `DrumEngine` | Splits each block at MIDI events (ENG-19), maps notes to pads (one layer, or two inside a crossfade zone), handles choke groups, per-pad polyphony and the global voice limit (fading voices use overflow slots), GUI auditions through a lock-free FIFO, and a gain ramp per pad, layer and mic slot: blend law × Smart gain × user polarity × pad level × master (§9.5) |

Key rules:

- **Sample-locked mics.** A voice's read position is `origin[mic] + (count + i) × increment`: computed from an integer sample count, never accumulated, so the result is the same for any block size (T-BLOCK-1). All mics of a voice share increment, interpolator, envelope and fades.
- **Zero latency.** Alignment is a start offset into the sample data; the sinc kernel reads ahead into the buffer's padding.
- **Real time.** `process()` never allocates, locks or does I/O (checked by T-RT-1). Voices, scratch buffers and tables are allocated in `prepare()`. Old data is freed on the message thread only.
- **Gain ramps** (`GainRamp`) are computed from their start value and a sample count (D-0018). Ramps exist per (pad, layer, mic slot) and are only updated while a voice plays that layer; a layer that starts from silence snaps to its target (D-0025). Polarity flips go through the ramp too, so toggling Ø during playback crossfades instead of clicking.
- **Per-mic gain split.** The voice holds what is fixed per hit (velocity × trim × library polarity × import correction); the ramp holds what the user can move (blend, Smart, user polarity, levels).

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
| Sound loading | `KitManager`'s `juce::ThreadPool` (2 threads, low priority). A finished load rebuilds and publishes the snapshot |
| Smart covariance (MIX-07) | The same pool. Started when a pad's timing leaves the library's; counts as pending work, so offline renders and tests wait for it |
| Auto-align | The calling thread (`KitManager::autoAlign`); the M5 Align view calls it from a background thread |
| Snapshot reclamation | Message-thread timer, 4 Hz (`KitManager` → `SnapshotStore::collectGarbage`) |
| Audio thread | `processBlock` → `DrumEngine::process`. No import code, no allocation, no locks (SPEC §15.1). The one exception is waiting for pending loads during an offline render (ST-09) |

## Tests (`tests/`)

| File | Covers |
|---|---|
| `ParametersTests`, `ProcessorTests` | Parameter set and IDs, fader taper, bus layouts, block sizes, state round trip, corrupt state, editor lifecycle |
| `ManifestTests` | JSON round trip, schema handling, overrides, atomic files, safe names |
| `DspTests` | Loudness vs BS.1770, onset, lag precision and polarity, resampler timing and quality |
| `MappingTests` | Patterns, mic suggestions and validation, layer tokens, clustering, velocity ranges, naming auto-detection |
| `ImportTests` | T-IMP-0…8 end to end on the demo generator: clean import, mapping, loudness layers, re-sync, consolidation, determinism, every check, incremental re-import, crash recovery |
| `BlendTests` | Blend laws, Linked normalisation, Smart gain against hand-computed values, Free mode, the MIX-05 drag rule, velocity-layer crossfade gains |
| `PhaseTests` | M3 render tests: T-NULL-2, T-POL-1, polarity flip during playback, T-ALIGN-1/2 (hand-made fixture libraries with band-limited pulses), T-SMART-1 (demo kit and a partly decorrelated close/overhead/room fixture), MIX-07 covariance, auto-align, Tight timing, layer overrides, blend commands, crossfade, M3 kit state |
| `EngineTests` | Through the real processor on an imported demo library: T-NULL-1 (bit-exact), T-MIDI-1, T-BLOCK-1 (every block size), T-RR-1, T-CLICK-1 (choke, steal, CC 120), T-RT-1 (no allocations, via `AllocationCounter`), library alignment, velocity maps, round robins, interpolation accuracy, snapshot reclamation, kit state. `[.benchmark]` measures CPU load |

`EngineRig.h` holds the shared demo library and processor rig of the render tests. `JuceTestEnvironment.cpp` gives each test run a JUCE message manager. `TestSupport.h` has a temp-folder helper and Catch2 printing for `juce::String`.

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
