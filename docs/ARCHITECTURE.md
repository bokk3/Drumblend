# Architecture

How the code is organised today (M0–M7). The target architecture for the engine, mixer and GUI is in `SPEC.md` §7–§15.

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
| `PluginProcessor` | Buses (stereo main + 15 stereo aux, disabled by default), owns the snapshot store, `KitManager` and `DrumEngine`. `processBlock` reads the transport, waits for pending loads in offline renders (ST-09) and hands the engine the channels of every bus the host has enabled. State: `DrumBlendState` → `Parameters` + `Kit` + `Editor` |
| `state/Parameters` | The 313 automatable parameters of SPEC Appendix A. IDs, order and version hint 1 are frozen (P-6). Includes the fader taper (D-0004) |
| `state/KitManager` | The kit on the non-audio side (below), including pre-load RAM estimates, over-budget policy handling, manual mic purge, and trigger-prioritised loading |
| `state/MemoryManager` | Process-wide shared sample cache (`SharedResourcePointer`) and RAM budget accounting across instances (MEM-04, MEM-08, MEM-10, MEM-12, D-0059) |
| `library/LibraryRegistry` | `libraries.json`: every library on this machine, shared by all instances, live updates, offline detection, and post-import mic metadata editing (LIB-19..22, MIC-10, D-0052, D-0058) |
| `import/ImportSession` | The Import Wizard's model over `runImport`: steps, pre-analysis loudness measurement, layer templates/overrides, hand assignments, Review edits, save/resume (D-0053, D-0058) |
| `gui/ImportWizard`, `gui/WizardPages` | The wizard overlay and its eight pages (including Map regex toggle, Mics drag-drop, Layers loudness scatter & range bar, Validate grouping/tech details, Review matrix & per-hit corrections); work runs on a worker thread |
| `state/Migration` | Schema upgrades of project state and kit presets, step by step (ST-04, D-0046) |
| `state/UndoHistory` | Undo/redo of user edits: snapshots of kit + parameters at the end of each gesture or kit edit (ST-10, D-0048) |
| `state/Presets` | Kit, mix and blend presets, starter kits, auto-fill (ST-05, D-0049) |
| `state/Settings` | Per-machine settings file (§13.4, D-0038), shared by all instances; the processor applies it to the engine and kit |
| `state/PreviewService` + `engine/Preview` | Previews rendered in the background through a private engine, played on Main at −6 dB (D-0041) |
| `PluginEditor` | The editor (below) |

## Editor (`source/gui/`, M5)

```
DrumBlendEditor (LookAndFeel, TooltipWindow, VBlankAttachment, DragAndDropContainer)
└─ content (logical size ≥ 1000 × 640, scaled 75–200 %)
   ├─ Header        logo, view tabs, CPU / voices / RAM (used/budget), master meter, settings
   ├─ KitView       PadGrid │ VelocityMicMap + CurveEditor + velocity settings │ MicBlendPanel (BlendPad) │ playback
   ├─ MixerView     PadStrip × 16 (scrolling) │ MicStrip × used slots (VCA + manual Purge) │ MasterStrip (meter, correlation, LUFS)
   ├─ AlignView     waveforms per mic + sum, offsets, polarity, correlation, auto-align, A/B
   ├─ BrowserView   libraries, categories, tags │ sound table (drag source) │ preview panel
   ├─ StatusBar     library / loading % / warnings / paging warning, MIDI light, help text of the hovered control
   ├─ SettingsPanel overlay (Libraries + inline Edit mics, Memory format/budget/breakdown, Sound, Display, About)
   └─ OverBudgetDialog non-modal overlay when a load exceeds the memory budget (MEM-05)
```

| File | Role |
|---|---|
| `EditorContext` | Shared by all views: selection (pad, edited layer; GUI-23), the frame tick (meter ballistics, pad flashes, change detection), listeners for selection / kit / parameter / settings changes, clipboards, helpers (pad name and colour, note names, mic colours) |
| `Controls` | `ValueControl` (fader, knob, bar, mini) with every GUI-22 interaction and an accessibility slider; `ParameterSource` (automatable parameter) or `FunctionSource` (kit state, Linked shares); `ParameterToggle` (Alt-click action); `ChoiceBox` |
| `Meters` | Level meter (peak + RMS, ticks, clip LED; vertical or horizontal) and correlation meter; repaint only their moving part (D-0045) |
| `BlendPadMath` | Blend pad geometry: corners, mean-value coordinates, nearest edge (MIX-11/12) |
| `LookAndFeel`, `Theme.h`, `Strings.h` | Drawing of JUCE widgets, design tokens, every user-visible string |

The GUI reads the engine only through atomics (meters, pad activity, voice count) and edits through the kit and the parameters (GUI-05). Views do nothing on a frame while hidden. Change detection is by counters: `KitManager::getChangeCount()` moves with every kit edit and load-state change; parameter changes (host automation included) set a flag that the next frame turns into `parametersChanged()`.

## Playback engine (`source/engine/`, M2–M4, M7)

```
GUI / host state ──► KitManager ──(loader threads + MemoryManager cache)──► SoundData (RAM: Float32 / Int24 / Int16)
                         │
                         └─ builds an immutable KitSnapshot ──► SnapshotStore ──acquire()──► DrumEngine (audio thread)
                                                                     ▲                           │
                                     collectGarbage() at 4 Hz ───────┘                           │
                                                                                                 ▼
  per pad:  voices ─► mono sum ── pan law ───────────────┐
                      stereo sum ─ width ─ balance ──────┴─► meter ─► Aux k (if enabled) or Main
  Main:     Σ pads ─► master fader ─► meter ─► Main output (mono Main: (L+R)/2)
```

| File | Role |
|---|---|
| `SoundData` | Decoded sound (`SampleSource`, ENG-24): per layer, per round robin, per mic a padded planar buffer (64 zeros each side) in `Float32`, packed `Int24` or TPDF-dithered `Int16` (MEM-02), page-prefaulted (MEM-10), with per-hit corrections, fingerprint change detection (MEM-14), `bad_alloc` resilience (MEM-07), manifest-only estimator `estimateSoundBytes` (MEM-03), and process-wide atomic live byte accounting. `activeVoices` counts voices playing it |
| `KitSnapshot` | Everything the audio thread needs except automatable parameters: per pad the sound, MIDI notes, velocity map, round-robin / trigger / alignment mode and custom offsets, blend mode and law, per-layer blend overrides, user polarity per mic, the re-measured covariance (MIX-07), Tight timing, polyphony, choke group and times, sound-mic → kit-slot map, and `purgedMicSlots` bitmask (MXR-06). `SnapshotStore` publishes it with an atomic pointer and frees old snapshots and sounds only when the audio thread no longer uses them (ENG-29/30) |
| `Velocity` | Velocity curve, zones with disabled and locked layers, intra-layer and extra range gain (VEL-01..08), all precomputed into 128-entry tables. `RoundRobin`: cycle, random without repeat, off; seeded xorshift (VEL-09..11) |
| `Interpolator` | Templated over `Float32`/`Int24`/`Int16` channel readers (MEM-02): Direct copy (bit-exact), Hermite, and Kaiser sinc (16/32/64 taps, β = 9.0, 512 phases, 9 cutoffs, D-0057) centred on the read position. At unity speed a fractional mic offset uses one kernel per block |
| `Voice` | One hit group: one read position for all mics (P-1), per-mic start offsets (corrections + alignment, PH-04/10) and constant gains (velocity × trim × polarity × correction), one envelope (attack, hold, decay, release, end fade) and one fade for steal/choke/all-sound-off (ENG-18) |
| `Blend` | Blend math (§9): Linked normalisation, Free faders, the four laws, Smart gain `g(w)` with the user polarity folded into the covariance, and the Linked drag rule (MIX-05). Real-time safe |
| `PhaseAnalysis` | Non-real-time, on the audio in RAM: auto-align (§10.5: band-passed cross-correlation or onsets, median over the round robins, polarity, confidence) and the covariance re-measurement for Smart (MIX-07) |
| `Mixer` | Pan laws, balance, the mute/solo matrix (MXR-07) |
| `Metering` | `MeterTap` (audio thread → atomics) and `MeterBallistics` (GUI side: hold, fall, RMS window, correlation, clip latch) |
| `DrumEngine` | Splits each block at MIDI events (ENG-19), maps notes to pads (one layer, or two inside a crossfade zone) with MEM-09 fallbacks (missing RR → another RR, missing layer → nearest preferring softer, missing/purged mic → absent), handles choke groups, per-pad polyphony and the global voice limit (fading voices use overflow slots), GUI auditions through a lock-free FIFO. Renders one pad channel at a time into its mono and stereo sums, applies pan, width and balance, meters it and routes it to its aux or to Main; then the master fader and meter on Main (§11, D-0033) |

Key rules:

- **Sample-locked mics.** A voice's read position is `origin[mic] + (count + i) × increment`: computed from an integer sample count, never accumulated, so the result is the same for any block size (T-BLOCK-1). All mics of a voice share increment, interpolator, envelope and fades.
- **Zero latency.** Alignment is a start offset into the sample data; the sinc kernel reads ahead into the buffer's padding.
- **Real time.** `process()` never allocates, locks or does I/O (checked by T-RT-1). Voices, scratch buffers and tables are allocated in `prepare()`. Old data is freed on the message thread only.
- **Gain ramps** (`GainRamp`) are computed from their start value and a sample count (D-0018): cell ramps per (pad, layer, mic slot), mute/solo ramps per (pad, mic slot), pan/width ramps per pad, one master ramp (D-0033). They only move while their pad plays; a pad or layer that starts from silence snaps to its targets (D-0025), and the master snaps while nothing plays. Polarity flips go through the ramps too, so toggling Ø during playback crossfades instead of clicking.
- **Per-mic gain split.** The voice holds what is fixed per hit (velocity × trim × library polarity × import correction); the ramps hold what the user can move (blend, Smart, user polarity, pad level, mic VCA, mute/solo).
- **Multi-out.** A pad routed to an aux the host has not enabled plays on Main (MXR-11). Main gets the master fader; aux outputs do not (MXR-10).
- **Meters** never lock: the audio thread adds into atomics, the GUI takes and resets them each frame (MXR-14).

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
  applyLayerOverrides            ImportPlan        loudness clustering, per-sound overrides, exclusions, renames (LAY-03)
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
| Auto-align | The calling thread (`KitManager::autoAlign`); the Align view calls it from its own background thread |
| Previews | `PreviewService`'s thread (1, low priority): load a browser sound, render through a private engine; the clip is handed to the player on the message thread |
| Editor | Message thread; one `VBlankAttachment` per editor drives meters and animations (GUI-04) |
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
| `MixerTests` | M4: pan laws, balance, mute/solo truth table, pan/width/balance renders (mono and stereo mics), mic VCA, mute/solo renders and their 5 ms fades (T-CLICK-1), T-MULTI-1, master on Main only, mono Main, block-size invariance with aux routing, meters and ballistics, T-RT-1 for the mixer |
| `LibraryTests` | M5b: wizard session = CLI (byte-identical manifests), hand assignments + Review edits + save/resume, adding sounds to a library, the registry (rename, other processes, offline), T-LIB-1, T-LIB-2, T-IMP-9 (damaged files), T-IMP-10 (12 naming schemes), the wizard GUI through every step and the quick path |
| `StateTests` | M6: T-STATE-1/2/3, T-MIG-1/2 (with `fixtures/state-v1.xml`), undo/redo (steps, automation is no step, 100-step limit, no reloads), kit/mix/blend presets, starter kits and auto-fill, the modified mark, MIDI learn (CC and note, applied in the same block, saved), moved / re-imported / renamed libraries (LIB-12, LIB-18) |
| `GuiTests` | M5: blend pad geometry (corners, edge midpoints, centre, round trips), text contrast, editor open time and every view, size and scale presets, the minimum size, accessible titles and tooltips on every control, shared selection and arrow keys, mixer controls (typed values, wheel, exclusive solo, rack = Mic Blend panel), Velocity × Mic map model, curve, Browser (filter, load, drag description, keep blend off), Align view (offsets, polarity), settings reaching the engine, editor frame cost. `[.screenshots]` renders every view to PNG for review |
| `PreviewTests` | M5: preview = pad render, −6 dB trim, preview player (interrupt, stop, rate change, freeing), preview service and level-matched A/B, browser preview, momentary loudness (EBU Tech 3341 case 1), settings file (round trip, invalid values, damaged file, other instances), velocity zones / disabled layers / vMin in the engine, pad copy/paste, mic slot identity, memory |
| `EngineTests` | Through the real processor on an imported demo library: T-NULL-1 (bit-exact), T-MIDI-1, T-BLOCK-1 (every block size), T-RR-1, T-CLICK-1 (choke, steal, CC 120), T-RT-1 (no allocations, via `AllocationCounter`), T-SR-1 (sample-rate onset accuracy + +12 st aliasing), ENG-07 safety fade, ENG-15/16 polyphony/steal, library alignment, velocity maps, round robins, interpolation accuracy, snapshot reclamation, kit state. `[.benchmark]` measures CPU load |
| `MemoryTests` | M7: T-MEM-1 (allocation-failure injection + partial load + MEM-09 fallbacks), T-MEM-2 (pre-load estimate vs actual across Float32/Int24/Int16), T-MEM-3 (missing RR/layer/mic/empty fallbacks), T-MEM-4 (Int24 bit-exact, Int16 TPDF ≤ −90 dBFS), T-MEM-5 (kit switch peak + shared cache + ENG-30 safety), T-MEM-6 (changed/truncated/deleted files), manual mic purge (MXR-06, MEM-11), over-budget headless policy & editor prompt (MEM-05/06), trigger-prioritised load order (MEM-16), and M7 GUI views |

`EngineRig.h` holds the shared demo library and processor rig of the render tests (pan law 0 dB as T-NULL-1 prescribes; buses can be enabled as a host does). `Fixture.h` writes hand-made one-sound libraries with mono or stereo mics. `JuceTestEnvironment.cpp` gives each test run a JUCE message manager. `TestSupport.h` has a temp-folder helper and Catch2 printing for `juce::String`.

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
