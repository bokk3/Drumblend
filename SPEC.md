# DrumBlend — Multi-Mic Drum Sampler (JUCE · VST3 + AU)

**Build specification & implementation prompt**

| | |
|---|---|
| Working title | **DrumBlend** (placeholder — product name, company, bundle IDs and plugin codes are set in §16.2 before the first public build) |
| Spec version | 0.3 (draft for review) — 2026-12-06 |
| Formats | VST3 (Windows x64, macOS Universal) + **AU v2 (macOS Universal — required for Logic Pro)** + Standalone (dev/test) |
| Target hosts | Logic Pro (macOS), FL Studio (Windows + macOS) |
| Framework | JUCE 9.0.6 (pinned, see DECISIONS D-0001), C++20, CMake |

> **Read this first — format correction.** Logic Pro does **not** load VST3 plugins; it only hosts Audio Units. "VST3 64-bit for Windows and Mac, target DAWs Logic and FL" therefore means: ship **VST3** (FL Studio on Windows and macOS) **and AU** (Logic Pro; FL Studio on macOS can use either). JUCE builds both from the same code. This is a hard requirement, not an option.

> **v0.2 changes:** import is a first-class pipeline with validation at import (§6.5–6.11). Microphones (§6.6) and velocity layers/round robins (§6.7) are configured at import. The library is RAM-resident with explicit memory edge-case handling (§7.7); disk streaming is dropped from v1. Kits address mics through a slot table so libraries with different mic sets can be combined (§6.12). New: Import Wizard GUI (§14.4.7), import and memory tests (§18.2), milestones M1/M5b/M7 (§19).

> **v0.3 changes:** no sample content is shipped. The client is the end user, and every user imports their own multi-mic recordings into their local install. Consequences: library registry and manager (§6.13), first-run experience and guided, auto-detecting import (GUI-57…60), portable sound references so projects survive a move to another machine (LIB-18), live library updates across instances (LIB-19), installer without sample content (§16.6), starter kits without audio (ST-05).

---

## Table of contents

0. [Instructions for the implementing agent](#0-instructions-for-the-implementing-agent)
1. [Product summary](#1-product-summary)
2. [Non-negotiable principles](#2-non-negotiable-principles)
3. [Platforms, formats, hosts](#3-platforms-formats-hosts)
4. [Glossary](#4-glossary)
5. [Scope (MoSCoW)](#5-scope-moscow)
6. [Sample library model & import](#6-sample-library-model--import)
7. [Audio engine architecture](#7-audio-engine-architecture)
8. [Velocity system](#8-velocity-system)
9. [Mic blend system](#9-mic-blend-system)
10. [Phase & timing integrity](#10-phase--timing-integrity)
11. [Virtual mixer](#11-virtual-mixer)
12. [Parameters & automation](#12-parameters--automation)
13. [State, presets, settings](#13-state-presets-settings)
14. [GUI specification](#14-gui-specification)
15. [Real-time safety & performance](#15-real-time-safety--performance)
16. [Project structure, build, CI, signing, installers](#16-project-structure-build-ci-signing-installers)
17. [Host compatibility: Logic Pro & FL Studio](#17-host-compatibility-logic-pro--fl-studio)
18. [Testing & acceptance](#18-testing--acceptance)
19. [Milestones](#19-milestones)
20. [Open questions for the client (with working defaults)](#20-open-questions-for-the-client-with-working-defaults)
- [Appendix A — Parameter table](#appendix-a--parameter-table)
- [Appendix B — Default MIDI maps](#appendix-b--default-midi-maps)
- [Appendix C — Phase quick reference](#appendix-c--phase-quick-reference)
- [Appendix D — Templates](#appendix-d--templates)

---

## 0. Instructions for the implementing agent

You are a senior C++ audio-plugin engineer with deep JUCE, DSP and DAW-host experience. You build this product from this document.

**Working method**

1. Read the whole document before writing code. Requirements use **MUST / SHOULD / MAY** (RFC 2119). Every requirement has an ID (`ENG-07`, `PH-03`, `GUI-12`, …). Reference IDs in commit messages, tests and code comments where it helps traceability.
2. Work **milestone by milestone** (§19). At the end of each milestone: build, run all unit tests, run pluginval (and auval on macOS), check the milestone's Definition of Done, write a short report, then **stop for review**.
3. Where this spec is silent or ambiguous, pick the simplest option consistent with §2, and log it in `docs/DECISIONS.md` (template in Appendix D). **Never assume facts about the user's recordings**: the import detects, validates and configures them (§6.5–6.8). Where something is still open, use the working defaults in §20 and keep them configurable.
4. Real-time rules (§15.1) are absolute. A feature that cannot satisfy them is redesigned, not shipped.
5. No third-party dependencies beyond §16.3 without approval.
6. Every engine/DSP module ships with unit tests. Phase-critical behaviour ships with **null tests** (§18.2).
7. `main` always builds on both platforms. Small, focused commits.
8. No stubs, fake data or `TODO`-gated behaviour inside a delivered milestone unless that item is explicitly out of scope for it.
9. Keep all user-visible strings in one place (`source/gui/Strings.h`) for later localisation.

---

## 1. Product summary

The user (the client is the first user) owns multi-mic drum recordings. Every sound was recorded at **several velocities** (soft → hard), optionally with **round-robin** takes, and every take was captured **simultaneously by several microphones** (e.g. condenser, ribbon, dynamic).

DrumBlend is a pad-based drum sampler that lets the user:

1. **Trigger** a sound per MIDI note; the incoming **velocity selects which recorded layer** plays (soft or hard hit), with a fully editable velocity map.
2. **Blend the microphones** per sound: e.g. 100 % condenser, or 50/50 ribbon + dynamic — and, if wanted, a **different mic blend per velocity layer** (e.g. soft hits more condenser, hard hits more dynamic).
3. Mix everything on a clear, good-looking **virtual mixer** (channel strips per pad, global mic faders, master, meters, multi-output routing).
4. Do all of this **without phase problems**: all mic recordings of a hit stay sample-locked, with tools to time-align and polarity-correct mics and to blend them at constant loudness.
5. **Import** multi-mic recordings through an Import Wizard in which the microphones and velocity layers are configured, and in which every hit group is validated (and repaired where possible) before it can reach a kit.

**Primary users:** producers, drummers and mix engineers in Logic Pro and FL Studio who have **their own multi-mic drum recordings** and want to play and blend them quickly. The plugin ships **without samples**: every user imports their own recordings into their local install. Users are musicians, not sample-library engineers, so the import must be guided and explain problems in plain language.

**Success criteria**

- A first-time user with a folder of multi-mic recordings gets from install to playing their own kit in under 10 minutes, without a manual.
- A user can load a kit, play it from MIDI, and get to "100 % ribbon on the snare, 60/40 condenser/dynamic on the kick" in under 30 seconds without reading a manual.
- Changing the mic blend never causes an unintended level jump of more than ±1 dB (Smart blend, §9.4) and never introduces comb filtering that wasn't in the recordings (§10).
- Passes pluginval (strictness 10) and auval; works in the host test matrix (§17) without crashes, dropouts or state loss.

---

## 2. Non-negotiable principles

| ID | Principle |
|---|---|
| P-1 | **One hit = one voice.** All mic recordings of one hit are played by one voice, from one shared read position, through identical processing. Mics are never triggered or timed independently. |
| P-2 | **Zero reported latency.** Mic alignment is done by sample start offsets (the data is already on disk), never by look-ahead buffers. |
| P-3 | **Bit-exact block-size independence** for static parameters: the same MIDI renders identically at any buffer size, including variable and odd sizes. |
| P-4 | **Sample-accurate MIDI.** A note at sample offset *k* inside a block starts at *k*. |
| P-5 | **Real-time safe audio thread**: no allocation, locks, file I/O, logging or system calls in `processBlock` (§15.1). |
| P-6 | **Stable identity.** Plugin codes, bundle IDs and parameter IDs are frozen once a build leaves the team; changing them breaks users' sessions. |
| P-7 | **The library is data, configured at import.** Mic list, velocity layers, round robins, alignment and calibration are defined during import (§6.5–6.11) and stored in the manifest, never in code. Engine limits: 8 mics, 32 velocity layers, 16 round robins per layer. |
| P-8 | **Native JUCE UI**, vector-drawn, resizable, HiDPI. No WebView. |
| P-9 | **Validate, never trust.** Nothing is assumed about how the recordings were edited. Every hit group is checked at import; problems are repaired with phase-safe metadata or excluded (§6.8). |
| P-10 | **RAM-resident, gracefully degrading.** v1 plays everything from RAM. Low memory, failed allocations and missing or changed files degrade the result (fewer RRs, compact storage, fallbacks) with a visible warning. Never a crash, a dropout or a blocked audio thread (§7.7). |

---

## 3. Platforms, formats, hosts

### 3.1 Build matrix

| Platform | Arch | Formats | Toolchain | Min OS (working default) |
|---|---|---|---|---|
| Windows | x64 | VST3, Standalone | MSVC 2022 or 2026, static CRT | Windows 10 64-bit |
| macOS | Universal (arm64 + x86_64) | AU v2, VST3, Standalone | Xcode 15+ | macOS 11 Big Sur |

- **PLAT-01** MUST build VST3 for Windows x64 and macOS Universal.
- **PLAT-02** MUST build AU v2 (type `aumu`, music device) for macOS Universal. Logic Pro only sees this format.
- **PLAT-03** SHOULD build a Standalone app for development and demos (shipping it is an open question, §20).
- **PLAT-04** MUST NOT build VST2 (deprecated, unlicensable) or AAX (out of scope; needs Avid/PACE signing — possible later).
- **PLAT-05** Windows ARM64 MAY follow later; nothing in the code may assume x86 (use JUCE SIMD abstractions, no raw SSE intrinsics without a fallback).

### 3.2 Host matrix

| Host | OS | Format used | Priority |
|---|---|---|---|
| Logic Pro (current 11.x or newer) | macOS (Apple Silicon + Intel) | AU | P0 |
| FL Studio (2025 or newer) | Windows | VST3 | P0 |
| FL Studio (2025 or newer) | macOS | VST3 and AU | P0 |
| Standalone | both | — | P1 |
| Others (Ableton Live, Cubase, Reaper, Studio One) | both | VST3/AU | P2: smoke test only |

Host-specific behaviour and quirks: §17.

---

## 4. Glossary

| Term | Meaning |
|---|---|
| **Library** | One imported collection of the user's recordings plus its manifest (§6). A user can have several. |
| **Sound** | One recorded drum sound (the client's "sample"), e.g. *Snare – Brass 14×6.5 – Center*. Has layers, round robins and mics. |
| **Velocity layer** (`L`) | One dynamic level of a sound. Index 0 = softest. |
| **Round robin** (`RR`) | Alternative takes at the same layer, to avoid the machine-gun effect. |
| **Hit** | One physical strike = one (Sound, Layer, RR). |
| **Mic** | One microphone channel (`micId`, e.g. `cond`, `ribbon`, `dyn`). Defined library-wide. |
| **Hit group** | All mic files of one hit. Recorded simultaneously; must stay sample-locked. |
| **Pad** | A slot in the plugin (16 by default) holding one Sound, triggered by one or more MIDI notes. |
| **Kit** | All pads + all settings = a preset. |
| **Voice** | One playback instance of a hit group. Renders all of its mic streams. |
| **Mic stream** | The per-mic reader inside a voice. |
| **Cell** `(p, m)` | The signal of mic *m* on pad *p* (sum of that mic over all voices of that pad). |
| **Mic blend** | The relative weights of the mics on a pad (or on one layer of a pad). |
| **Mic VCA** | Global per-mic level fader that scales mic *m* on every pad. |
| **Alignment offset** | Per-mic time shift (fractional samples) applied as a start-offset. |
| **Trim** | Per-mic calibration gain from the library so all mics are equally loud at 100 %. |
| **Import profile** | Saved import configuration (naming pattern, mics, layer rules, fix policies, output options), reusable for every recording session with the same setup. |
| **Correction** | Per-hit, per-mic metadata written by an import fix (start offset, polarity, gain, DC). Repairs editing errors without touching the audio. |
| **Mic slot** | One of the kit's 8 mic positions, bound to a library mic. Parameters and mixer strips address slots (§6.12). |

---

## 5. Scope (MoSCoW)

### Must (v1.0)

- 16 pads, each loads any Sound from the library; MIDI note mapping + MIDI learn.
- Velocity layers with editable zones, velocity curve, layer lock, intra-layer dynamics.
- Round robin (cycle / random-no-repeat / off), deterministic.
- Multi-mic playback, sample-locked (P-1), up to 8 mics per sound.
- Mic blend per pad (Linked % mode and Free mode), blend pad (2/3/4+ mic shapes), per-layer blend overrides.
- Blend laws incl. Smart (loudness-compensated) blend.
- Per-mic polarity and alignment (As recorded / Library aligned / Custom), Align view with auto-align.
- Choke groups, per-pad polyphony, click-free voice stealing.
- Pad envelope (attack, hold, decay, release in gated mode), tune/fine, sample start.
- Virtual mixer: pad channels, mic VCAs, master, mute/solo matrix, pan/width, meters, correlation meter.
- Multi-output (main + 15 stereo aux).
- Kit presets, mixer presets, undo/redo, full state recall in host projects.
- Library browser with search, tags and preview.
- Import pipeline: Import Wizard (plugin + Standalone) and CLI, with mic and velocity-layer configuration, validation with phase-safe fixes, analysis and import profiles (§6.5–6.11).
- RAM-resident sample engine with memory budget, compact storage formats, graceful degradation and fallbacks (§7.7); mic purge; shared sample cache across instances.
- Several libraries side by side; kit mic slot table (§6.12).
- Library manager (§6.13), first-run/empty states, guided import with auto-detection (GUI-57…60); starter kits without audio.
- Resizable vector GUI, 75–200 % scale.
- Installers (Windows, macOS), code signing, notarisation.

### Should (v1.0 if schedule allows, otherwise v1.1)

- Velocity layer crossfade (off by default, §8.5).
- Hit-onset normalisation ("tight timing", §10.6).
- Momentary LUFS on master.
- Dynamic parameter names in hosts that support it.

### Could (later)

- **Phase rotation per mic** (0–180°, zero-latency via precomputed Hilbert transform, §10.9).
- Velocity-morphing mic blend (blend at soft end → blend at hard end, continuous).
- Per-channel EQ/compressor/transient shaper and aux reverb sends.
- Per-mic output routing (mic buses as real outputs).
- Hi-hat CC4 openness articulation switching.
- FLAC-compressed storage for consolidated imports.
- Windows ARM64, AAX.

### Won't (v1)

- VST2, AAX, AUv3/iOS, Linux.
- Direct-from-disk streaming (RAM-resident by decision; the `SampleSource` abstraction keeps it possible later).
- Shipping sample content; sample encryption (users import their own recordings).
- Sample editing/recording inside the plugin.
- Built-in sequencer/groove library.

---

## 6. Sample library model & import

### 6.1 Hierarchy

```
Library
 ├─ mics[]                (library-wide: id, name, colour, channels, defaults)
 └─ Sound[]               (e.g. "SN_Brass14x65_Center")
     ├─ meta              (category, tags, name, recommended settings)
     ├─ calibration       (per mic: trimDb, polarity, alignOffsetSamples; covariance per layer)
     └─ Layer[] (0 = softest)
         ├─ velRange      (recommended [lo, hi])
         ├─ loudness      (measured)
         └─ RR[]
             ├─ onsetSample (measured on reference mic)
             ├─ corrections { micId → startOffset, polarity, gain, dc }   (import fixes)
             └─ files { micId → path } + fingerprints   ← one HIT GROUP
```

- **LIB-01** A sound MAY lack a mic that exists in the library; the engine treats it as absent (not silent-at-full-weight) and renormalises the blend over available mics (§9.2).
- **LIB-02** Mic files may be mono or stereo; channel count is fixed per mic per library (`channels` in `library.json`).
- **LIB-03** Supported source formats: WAV 16/24/32-float, 44.1–192 kHz. All files of one library share one sample rate (validator enforces).

### 6.2 On-disk layout

Every import creates (or extends) one library on the user's machine. Libraries live in the **libraries folder** (default `Documents/<Company>/<Product>/Libraries/`, changeable in Settings), one sub-folder per library. In *Reference in place* mode a library folder holds only the manifests; in *Consolidate* mode it also holds the audio under `Sounds/` (§6.10).

```
<LibraryRoot>/
  library.json                 # library manifest (written by import, editable)
  index.json                   # generated by import: all sounds, tags, file lists
  Sounds/
    Snare/
      SN_Brass14x65_Center/
        sound.json             # generated by import
        SN_Brass14x65_Center__cond__v01__rr01.wav
        SN_Brass14x65_Center__ribbon__v01__rr01.wav
        SN_Brass14x65_Center__dyn__v01__rr01.wav
        ...
```

### 6.3 File naming convention (proposal — confirm with client, §20)

```
{SoundId}__{micId}__v{layer:02}__rr{rr:02}.wav
```

- Double underscore as field separator, so sound IDs may contain single underscores.
- `v01` = softest layer. `rr01` = first take.
- This is the naming written when an import is **consolidated** (§6.10). Source files can use any naming: the import Map step parses them with a configurable token pattern or regex (§6.5, GUI-51).

### 6.4 Manifests (JSON, parsed with `juce::JSON`)

`library.json`:

```json
{
  "schema": 1,
  "id": "com.client.drumlib",
  "name": "Client Drum Library",
  "version": "1.0.0",
  "sampleRate": 48000,
  "referenceMic": "cond",
  "mics": [
    { "id": "cond",   "name": "Condenser", "short": "CND", "colour": "#4FC3F7", "kind": "close", "channels": 1, "defaultWeight": 1.0, "aliases": ["C414", "414"] },
    { "id": "ribbon", "name": "Ribbon",    "short": "RIB", "colour": "#FFB74D", "kind": "close", "channels": 1, "defaultWeight": 0.0, "aliases": ["R121"] },
    { "id": "dyn",    "name": "Dynamic",   "short": "DYN", "colour": "#F06292", "kind": "close", "channels": 1, "defaultWeight": 0.0, "aliases": ["SM57"] }
  ],
  "defaults": { "alignmentMode": "library", "blendLaw": "smart" },
  "import": { "tool": "DrumBlend 1.0.0", "profile": "StudioA.dbimport", "date": "2026-12-06", "outputMode": "consolidate" }
}
```

`sound.json` (generated, then hand-editable):

```json
{
  "schema": 1,
  "id": "SN_Brass14x65_Center",
  "name": "Brass 14x6.5 Center",
  "category": "Snare",
  "tags": ["brass", "bright", "medium-tuning"],
  "mics": ["cond", "ribbon", "dyn"],
  "calibration": {
    "cond":   { "trimDb": 0.0,  "polarity": 1,  "alignSamples": 0.0,   "alignConfidence": 1.0 },
    "ribbon": { "trimDb": 4.7,  "polarity": -1, "alignSamples": 21.3,  "alignConfidence": 0.86 },
    "dyn":    { "trimDb": 2.1,  "polarity": 1,  "alignSamples": 4.6,   "alignConfidence": 0.93 }
  },
  "interLayerStepDb": 3.8,
  "layers": [
    {
      "index": 0, "name": "pp", "velRange": [1, 24], "loudnessLufs": -31.2,
      "covariance": [[1.0, 0.62, 0.81], [0.62, 1.0, 0.58], [0.81, 0.58, 1.0]],
      "rr": [
        { "index": 0, "onsetSample": 96, "lengthSamples": 88213,
          "files": { "cond": "SN_Brass14x65_Center__cond__v01__rr01.wav",
                     "ribbon": "SN_Brass14x65_Center__ribbon__v01__rr01.wav",
                     "dyn": "SN_Brass14x65_Center__dyn__v01__rr01.wav" },
          "fingerprints": { "cond": { "size": 529278, "mtime": 1764511331, "sha256": "9f3a2c41..." } },
          "corrections": { "ribbon": { "startOffset": 3.0, "polarity": 1, "gainDb": 0.0, "dc": 0.0, "check": "QA-02", "by": "auto" } } }
      ]
    }
  ],
  "recommended": { "chokeGroup": 0, "polyphony": 8 }
}
```

- **LIB-04** All JSON has a `schema` integer. Loaders MUST reject unknown major schemas with a clear message and MUST ignore unknown fields.
- **LIB-05** `alignSamples` is the fractional (sub-sample) **start offset** applied to that mic, relative to the reference mic. Positive = this mic hears the hit later, so its first *n* samples are skipped to advance it (§10.3). Negative = the mic is delayed. The UI uses the same sign convention.
- **LIB-06** `covariance` is the normalised K-weighted covariance of the trimmed, polarity-corrected, *library-aligned* mic signals (§9.4). Optional; if absent, Smart blend falls back to the Compromise law.
- **LIB-16** Per-hit `corrections` are **always applied**, in every alignment mode, because they restore the as-recorded relationship that editing broke. Effective start offset of mic *m* in a hit = `correction.startOffset(hit, m)` + `alignSamples(sound, m)` (Library/Custom modes only) + voice offsets (pad start, onset normalisation — identical for all mics).
- **LIB-17** `fingerprints` (size, mtime, SHA-256) detect files that changed after import (IMP-04, MEM-14).

### 6.5 Import pipeline

Import is the only way audio enters a library. It runs in two front-ends that share one `import/` core module, the same validation rules and identical output:

- the **Import Wizard** inside the plugin editor and the Standalone app (§14.4.7) — the normal way for every user to import their own recordings into their local install;
- the **CLI** `drumblend-import` — for power users (batch imports, scripting) and our own automated tests. Optional to ship.

```
1 Source    choose folder(s)/files, recursive scan, read headers only
2 Map       parse names with a token pattern → sound / mic / layer / RR; manual fix-up table
3 Mics      configure microphones (§6.6)
4 Layers    configure velocity layers & round robins (§6.7)
5 Validate  run every check (§6.8); errors block, warnings need acknowledgement; apply fixes
6 Analyse   onsets, trims, alignment, polarity, covariance, loudness (§6.9)
7 Review    per sound: listen per mic/layer/hit, waveform overlay, override any value
8 Write     manifest + optionally consolidated audio (§6.10); save import profile (§6.11)
```

- **IMP-01** Import is **non-destructive**: source files are never modified. Fixes are stored as metadata (per-hit corrections, exclusions, gains) wherever possible. Audio is only rewritten when consolidating (format/sample-rate conversion), and only into the library folder.
- **IMP-02** Deterministic: same sources + same profile → byte-identical manifests.
- **IMP-03** Analysis runs on a background pool (≤ cores − 2 threads, below-normal priority), cancellable, with progress. Inside a DAW the plugin keeps playing normally during an import; nothing runs on the audio thread or blocks the host UI.
- **IMP-04** Incremental re-import: running import again on a folder with an existing library detects added/changed/removed files (fingerprints, LIB-17) and re-analyses only the affected sounds. User overrides made in Review are preserved and flagged if they no longer apply.
- **IMP-05** Import sessions can be saved and resumed (large libraries, multiple recording days).
- **IMP-06** The Source and Map steps read headers only (fast). Audio is decoded from Validate onwards, one hit group at a time, so import memory stays bounded regardless of library size.
- **IMP-07** Supported inputs: WAV, AIFF, FLAC; 16/24/32-bit integer and 32-bit float; mono/stereo; 44.1–192 kHz. Anything else is listed as "unsupported" with the reason.

### 6.6 Microphone configuration (at import)

The mic set is not hard-coded anywhere; it is defined per library during import.

- **MIC-01** Detection: the Map step collects every distinct value of the `{mic}` token (e.g. `C414`, `R121`, `SM57`, `OH_L`, `OH_R`). Each becomes a candidate mic with its file count.
- **MIC-02** Per mic the user sets: **ID** (stable, lowercase, auto-suggested), **display name**, **short name** (3–4 chars, for strips), **colour**, **kind** (close / overhead / room / other — used for grouping and by QA-11), **channels** (mono/stereo), **default weight**, **include/exclude**.
- **MIC-03** **Aliases**: several tokens can map to one mic (e.g. `C414`, `414`, `Cond` → `cond`) to absorb inconsistent naming.
- **MIC-04** **Stereo from split files**: two tokens (e.g. `OH_L` + `OH_R`) can be combined into one stereo mic. The pair is validated like a hit group (QA-01/02).
- **MIC-05** **Stereo → mono**: a stereo mic whose channels are identical (difference below −90 dBFS) is offered for conversion to mono (halves its RAM).
- **MIC-06** **Reference mic**: one mic is the timing reference for alignment. Default: the mic with the earliest median onset (the closest mic).
- **MIC-07** **Order**: drag to reorder; the order becomes the default mic slot order in kits and mixer.
- **MIC-08** Limits: 1–8 included mics per library. With more than 8 candidates the user must exclude or merge before continuing.
- **MIC-09** **Map to an existing mic set**: when importing next to an existing library, candidates can be mapped onto that library's mic IDs ("these SM57 files are the same `dyn` mic as in my first library"). Kits can then mix sounds from both libraries within one mic slot table (§6.12).
- **MIC-10** After import, display name, short name, colour, kind, default weight and order can be edited without re-import. Changing ID, channels or inclusion triggers an incremental re-analysis.
- **MIC-11** Per-sound mic subsets are allowed (e.g. a sound without a room mic). The Review step shows a sound × mic availability matrix.

### 6.7 Velocity layer & round-robin configuration (at import)

- **LAY-01** **Layer source**, set per import and overridable per sound:
  - **Token** — a filename token gives the layer: an index (`v01`), a dynamic name (`pp p mp mf f ff`, `soft medium hard` — editable mapping table) or a MIDI velocity value (`vel127`).
  - **Folder** — the layer comes from a sub-folder name (same mapping table).
  - **Loudness clustering** — no layer information (e.g. files numbered by take): every hit of the sound is measured (K-weighted loudness of the reference mic, onset → onset + 300 ms) and clustered into *N* layers. *N* is set by the user or chosen automatically at the largest loudness gaps. The wizard shows a loudness scatter plot with draggable cluster boundaries.
- **LAY-02** Layers are always **ordered by measured loudness**. If the token order disagrees, the wizard warns (QA-04) and offers "order by loudness".
- **LAY-03** Per sound the user can rename, reorder, **merge** two layers (their hits become RRs of one layer), **split** a layer in two by loudness, **exclude** a layer or single hits (bad takes) and move single hits between layers.
- **LAY-04** **Default velocity ranges** (library defaults; pads can still edit their own zones, §8.2): Loudness-proportional (default) · Equal splits · From token (MIDI velocity in the name) · Custom (drag). Stored as `velRange` per layer.
- **LAY-05** **Round robins**: from an `{rr}` token, or "all hits in the same layer are RRs" (ordered by name/take number). RR count may differ per layer; the engine handles unequal counts.
- **LAY-06** Limits: 1–32 layers per sound, 1–16 RR per layer. With more than 16 hits in a layer the user chooses which to keep (default: the 16 closest to the layer's median loudness).
- **LAY-07** **Templates**: a layer configuration (count, names, token mapping, range strategy) can be applied to all sounds at once or to all sounds of a category, then adjusted per sound.

### 6.8 Import validation & fixes

Nothing is assumed about how the files were recorded or edited (P-9). Checks run per hit group (G), per sound (S) or per library (L).

| ID | Scope | Check | Level | Offered fix (always phase-safe) |
|---|---|---|---|---|
| QA-01 | G | All mic files of a hit have the same length | ERROR | If the starts are consistent (QA-02 passes): pad shorter files with trailing silence. Otherwise use the QA-02 fix |
| QA-02 | S | Inter-mic lag per hit is consistent across all hits of the sound (spread > 0.05 ms WARN, > 0.25 ms ERROR) | ERROR / WARN | **Re-sync** (see IMP-16) |
| QA-03 | S | Polarity of each mic is consistent across hits | ERROR | Per-hit polarity correction |
| QA-04 | S | Not normalised per file: peaks clustered at one value (e.g. −0.1 dBFS) across layers; mic level ratios stable across layers (≤ 1.5 dB); loudness rising with layer index | WARN | Reorder layers by loudness. If normalised: restore the step between layers from an estimated or user-entered dB value, stored as a per-layer gain (same for all mics) |
| QA-05 | L | Sample rate, bit depth and channel count consistent per mic | ERROR | Convert during consolidation (§6.10), always per complete hit group with identical settings |
| QA-06 | G | Clipping (≥ 3 consecutive samples at ±FS) | WARN | Accept / exclude hit |
| QA-07 | G | DC offset above −60 dBFS | WARN | Constant mean subtraction applied at load (`dc` correction). Never a high-pass filter |
| QA-08 | G | Truncated attack (first sample above −40 dBFS) or pre-roll > 20 ms | WARN | Truncated: accept / exclude. Long pre-roll: trim the same amount from every mic of the group (correction) |
| QA-09 | G | Cut tail (last 10 ms above −60 dBFS) | WARN | Engine end-fade with identical length for all mics of the group |
| QA-10 | S | A hit lacks a mic that other hits of the sound have | ERROR | Exclude hit, or mark the mic absent for that hit (blend renormalises, LIB-01) |
| QA-11 | S | All lags ≈ 0 (< 0.02 ms) between mics of different `kind`, or every file starts exactly at its own transient | WARN | No fix possible: "Files appear trimmed per file; the natural time of arrival is lost. *As recorded* will sound aligned." |
| QA-12 | G | Silent or near-silent file (peak < −60 dBFS) | WARN | Mark mic absent for that hit / exclude hit |
| QA-13 | L | Duplicate audio (identical content hash under different names) | WARN | Keep one |
| QA-14 | G | Corrupt, unreadable or zero-length file | ERROR | Exclude |
| QA-15 | G | Very long (> 60 s) or very short (< 10 ms) file | WARN | Accept / exclude |
| QA-16 | L | Files the pattern could not parse | WARN | Assign manually in the Map step, or ignore |
| QA-17 | L | Path problems: Windows path > 260 chars, characters invalid on the other OS, names that differ only in case (clash on macOS) | WARN | Consolidation writes safe names |
| QA-18 | S | Lags form several clusters (mics were moved between takes) | WARN | Split the sound by cluster, or keep one cluster and exclude the rest |

- **IMP-08** Errors block **Write** until fixed or until the affected hits/sounds are excluded. Warnings need acknowledgement (per check, with "apply to all").
- **IMP-09** Every fix is recorded in the manifest (check ID, `auto` or `user`) and listed in the import report (HTML + CSV), so the user can audit every change.
- **IMP-10** Fixes never add frequency-dependent or time-varying processing to individual mics. The only per-mic corrections are phase-neutral: start offset, polarity, constant gain, constant DC subtraction.
- **IMP-16** **Re-sync** (QA-02 fix). Assumption: within one sound the mics did not move, so the true acoustic lag of mic *m* vs the reference is constant. For every hit *h*, measure `lag(h, m)` (§10.5); take the median `M(m)` over all hits; store `correction.startOffset(h, m) = lag(h, m) − M(m)`. After correction every hit has lag `M(m)`, i.e. the as-recorded relationship is restored without touching the audio. Hits whose measurement confidence is < 0.5 are listed for exclusion. If the lags show no majority cluster (files cut arbitrarily), the wizard offers per-hit onset alignment instead; *As recorded* is then unavailable for that sound and the Align view says so.

### 6.9 Analysis (measurements)

Per sound, after fixes:

- **Onset** per hit on the reference mic: envelope follower, first crossing of −30 dB relative to peak, refined to the preceding zero crossing.
- **Trim** per mic: K-weighted (ITU-R BS.1770) loudness over [onset, onset + 300 ms] on the loudest layer, set so every mic at 100 % matches the reference mic (clamped ±18 dB).
- **Alignment + polarity** per mic vs reference (algorithm §10.5): median over all hits, plus spread and confidence.
- **Covariance** per layer (§9.4).
- **interLayerStepDb**: median loudness difference between adjacent layers.
- **Velocity ranges** per the chosen strategy (LAY-04).

### 6.10 Output

- **IMP-11** Two output modes:
  - **Reference in place** (default): the manifest points to the original files (relative paths under the library root, absolute otherwise). Fastest; the sources must stay where they are.
  - **Consolidate** (recommended when sources are scattered, on a removable drive, or need conversion): writes files into the library structure with the naming of §6.3. Converts where needed: 24-bit WAV (32-bit float if the source is float), optional target sample rate (keep / 48 kHz / 44.1 kHz), identical-channel stereo → mono, pre-roll trims. Resampling uses one high-quality linear-phase SRC with identical settings for every file of a hit group, and its group delay is compensated so onsets do not move (PH-03).
- **IMP-12** Writing is transactional: everything is written to a temporary folder in the target volume and renamed at the end. An interrupted or failed import never leaves a half-written library; the previous version stays intact. A lock file stops two plugin instances (or the CLI) from writing the same library at the same time; the second one is told which instance is importing.
- **IMP-13** Free disk space is checked before consolidation; the Write step shows projected disk size and projected RAM per typical kit.

### 6.11 Import profiles

- **IMP-14** An import profile stores the token pattern, mic configuration (IDs, names, aliases, colours, kinds, order, reference), layer source and mapping table, range strategy, RR rules, validation thresholds, fix policies and output options. JSON file `*.dbimport` in `Documents/<Company>/<Product>/Import Profiles/`. The client reuses one profile for every recording session of the same setup.
- **IMP-15** CLI: `drumblend-import --profile StudioA.dbimport --source <dir> --out <libraryRoot> [--report report.html] [--strict]`. `--strict` turns warnings into errors (used in our CI on the test fixtures). Exit code ≠ 0 on any error.

### 6.12 Runtime library access & mic slots

- **LIB-09** The library registry (§6.13) lives in per-machine settings, not in project state. Projects reference sounds portably (LIB-18), so sessions can move between machines and between Windows and macOS.
- **LIB-10** `index.json` is loaded once per process into a `SharedResourcePointer<LibraryIndex>`; all plugin instances share it.
- **LIB-11** Decoded sample data is held in a process-wide `SharedResourcePointer<SampleCache>`, reference-counted per hit group, so ten instances using the same snare load it once.
- **LIB-12** Missing library or missing sounds: the pad shows a "missing" state, the rest of the kit keeps working, and **Locate library…** lets the user relink (point to the moved library or source folder; sounds are re-matched by `soundId` and fingerprint). Settings are never lost because of missing files.
- **LIB-13** Several libraries can be installed side by side (e.g. one per recording session or drum kit), each with its own root and `libraryId`.
- **LIB-14** **Kit mic slot table**: a kit has 8 mic slots, each bound to a mic (`libraryId:micId`; libraries mapped via MIC-09 share IDs). Slots are filled in library mic order when the first sound is loaded and extended when a sound brings a new mic. Parameters `padNN_micN` and `micN_*` address **slots**, not library mics. If a sound would need a 9th slot, loading is refused with a message suggesting mic mapping (MIC-09).
- **LIB-15** The slot table is part of kit state; strip labels and colours come from the bound mic.
- **LIB-18** **Portable sound references.** Because everyone imports locally, the same recordings get a different `libraryId` on another machine. Kits therefore store per pad: `libraryId`, library name, `soundId` and an **audio fingerprint** of the sound (SHA-256 of the reference-mic file of the loudest layer, RR 1). Resolution order on load: same `libraryId` → same library name + `soundId` → same fingerprint in any installed library. Matches by name or fingerprint are remapped automatically and reported once ("3 pads were matched to library 'Studio A'"). No match → missing state (LIB-12). Kits shared between users resolve the same way when the recipient has imported the same recordings.
- **LIB-19** **Live updates.** When an import, re-import or library removal finishes, every plugin instance in the process refreshes its browser and re-resolves its missing pads (`ChangeBroadcaster` on the shared `LibraryIndex`). Instances in other processes (Logic's out-of-process hosting, a second DAW) notice through the registry file's modification time (checked every 2 s on the message thread).

### 6.13 Library registry & management

- **LIB-20** A per-machine registry `libraries.json` (next to `settings.json`, §13.4) lists every library: `libraryId` (UUID created at first import), name, manifest folder, source folder(s), output mode, mic set, sound count, size, import date, profile used. Writes are atomic (ST-11).
- **LIB-21** **Library manager** (Settings → Libraries, and the Browser header): rename, add sounds (import into an existing library), re-import (incremental, IMP-04), relocate source folder, convert Reference in place ↔ Consolidated, open report, remove. Removing asks for confirmation, lists open kits/pads that use the library, and never deletes the user's source recordings. Consolidated audio is deleted only after a second explicit confirmation.
- **LIB-22** A library whose source folder is unreachable (drive unplugged) stays in the registry, greyed out as "offline", and comes back automatically when the folder reappears.
- **LIB-23** Adding sounds to an existing library requires a compatible mic set, or a mic mapping (MIC-09).

---

## 7. Audio engine architecture

### 7.1 Threads

| Thread | Responsibilities | May block? |
|---|---|---|
| Audio (host) | MIDI parsing, voice rendering, mixing, metering accumulation | **Never** (exception: offline render wait, §13.3) |
| Message (GUI) | Editor, parameter gestures, kit edits, undo, publishing snapshots | Yes (briefly) |
| Loader pool (cores − 1, max 8) | Reading/decoding hit groups, building `SoundData`, prefaulting (§7.7) | Yes |
| Import pool (≤ cores − 2, below-normal priority) | Import validation, analysis, consolidation (§6.5) | Yes |
| Analysis (1 thread, low priority) | Auto-align, covariance recompute, waveform thumbnails | Yes |

Communication: lock-free SPSC FIFOs (`juce::AbstractFifo`), atomics, and immutable snapshots published by atomic pointer swap (§7.8).

### 7.2 Signal flow

```
MIDI in ──► Event splitter (sample-accurate) ──► Pad trigger ──► Velocity mapper ──► Layer + RR select
                                                                                         │
                                                                                         ▼
                                    ┌───────────────────────── VOICE (one hit group) ─────────────────────────┐
                                    │ shared read position (double) · shared rate · shared envelope           │
                                    │                                                                          │
                                    │  mic 1 stream ─ interp ─ × cellGain(p,L,1) ─┐                            │
                                    │  mic 2 stream ─ interp ─ × cellGain(p,L,2) ─┼─► per-mic outputs of voice │
                                    │  mic N stream ─ interp ─ × cellGain(p,L,N) ─┘   (× envelope × velGain)   │
                                    └──────────────────────────────────────────────────────────────────────────┘
                                                           │ sum over voices of pad p
                                                           ▼
                      PAD CHANNEL p:  monoSum (mono mics) ──► pan law ──┐
                                      stereoSum (stereo mics) ► balance + width ─┴─► pad level · mute/solo ─► routing
                                                                                                               │
                                                     ┌─────────────────────────────────────────────────────────┤
                                                     ▼                                                         ▼
                                           MAIN bus ► master level ► meters ► Main out              AUX out k (2..16)

cellGain(p, L, m) = trim(sound, m) · blendAmp(p, L, m) · smartComp(p, L) · micVCA(m) · polarity(p, m) · soloMute(p, m)
```

- **ENG-01** Mic VCAs are gain multipliers inside `cellGain`, not separate audio buses (they behave like console VCA groups). This keeps the topology linear and lets the pad channel be the single audio path per pad.
- **ENG-02** All per-cell gains are computed at control rate (once per block, or per sub-block after a MIDI event) and **ramped linearly per sample** to their new value (default 10 ms ramp). Ramps start at the target value after `prepareToPlay` and on the first note (no fade-in from 0). No zipper noise on automation.
- **ENG-03** Internal processing is 32-bit float, planar. Read positions are `double`.

### 7.3 Voice & mic streams

- **ENG-04** `Voice` owns: pad index, `SoundData*` (with usage counter, §7.8), layer, RR, `double readPos`, `double increment`, envelope state, velocity gain, choke/steal fade state, and an array of `MicStream` (max 8).
- **ENG-05** `MicStream` holds only: source pointer (RAM sample buffer in any MEM-02 storage format), per-mic **start offset** (fractional samples, §10.3), channel count, end position. It has **no independent timing state**. Its read position is always `voice.readPos + micOffset[m]`.
- **ENG-06** Voices are preallocated (pool size = max voices setting, default 128, range 32–512) at `prepareToPlay`. No allocation on note-on.
- **ENG-07** A voice ends when the envelope reaches silence or every mic stream has passed its end. Streams that end earlier output zeros (with a 64-sample safety fade if the last sample is above −80 dBFS).
- **ENG-08** Voice output is accumulated directly into per-pad `monoSum`/`stereoSum` scratch buffers (no per-voice buffers beyond one scratch block).

### 7.4 Resampling / interpolation

The voice's `increment = (sourceRate / hostRate) · 2^((tune + fine/100) / 12)`. One interpolator per voice, applied identically to every mic stream (P-1).

- **ENG-09** Interpolator implementations:
  - `Direct` — used automatically when increment is exactly 1.0 and all offsets are integer: plain copy, **bit-exact** (enables null tests).
  - `Hermite4` — "Eco" quality.
  - `Sinc` — windowed-sinc polyphase (Kaiser window, β ≈ 9), 16 taps realtime ("Standard"), 32 ("High"), 64 for offline render ("Ultra"). Cutoff = 0.95 · min(1, 1/increment) to avoid aliasing on pitch-up or downsampling.
- **ENG-10** The sinc kernel is **centred** on the read position (non-causal). This is allowed because the sample data is available ahead of time; it gives zero group delay and therefore no onset shift and no latency. Sample buffers MUST provide `taps/2` samples of margin on both sides (zeros before sample start).
- **ENG-11** Quality settings: realtime quality (Eco / Standard / High, default Standard) and offline quality (High / Ultra, default Ultra, used when `isNonRealtime()`).
- **ENG-12** Changing host sample rate never requires reloading samples (rate conversion is part of interpolation).

### 7.5 Envelope, polyphony, choke, stealing

- **ENG-13** Per-pad envelope shared by all mic streams of a voice: Attack 0–200 ms (linear), Hold 0 ms–∞, Decay Off / 10 ms–20 s (exponential to −80 dB), Release 1 ms–5 s (Gate mode only).
- **ENG-14** Trigger mode per pad: **One-shot** (default; note-off ignored) or **Gate** (note-off starts release).
- **ENG-15** Per-pad polyphony 1–32 (default from sound `recommended`, else 8). When exceeded, the oldest voice of that pad is stolen with the **steal fade** (default 5 ms, settings 1–20 ms).
- **ENG-16** Global voice limit: stealing priority = voices already fading → quietest (envelope × velocity gain × pad level) → oldest.
- **ENG-17** Choke groups 1–16 (0 = none). A note-on on a pad in group *g* fades out all voices of *other* pads in group *g* using the **choked pad's** choke time (default 20 ms, range 1–500 ms). Option per pad: **Self-choke** (mono per pad).
- **ENG-18** All fades (steal, choke, release, mute) are applied to the shared voice envelope → identical across mics → phase-safe and click-free.

### 7.6 MIDI handling

- **ENG-19** The block is split at every MIDI event timestamp; voices are rendered in sub-blocks so events land on their exact sample (P-4).
- **ENG-20** Note-on with velocity 0 = note-off. Each pad can listen to up to 4 notes on a selectable channel (Omni default).
- **ENG-21** CC 120 (All Sound Off) → immediate 5 ms fade of all voices. CC 123 (All Notes Off) → note-off to all gated voices. Sustain, pitch bend and aftertouch are ignored in v1.
- **ENG-22** GUI pad auditions are sent to the audio thread via an SPSC FIFO and processed at the start of the next block.
- **ENG-23** MIDI learn for pad notes and for any automatable parameter (CC → parameter, stored in kit state).

### 7.7 Sample memory: RAM-resident, with edge cases

**Decision:** v1 keeps all sample data of the loaded sounds in RAM; there is no disk streaming (P-10). Running short of memory or meeting broken files degrades the result visibly, but never crashes the plugin, causes dropouts or blocks the audio thread.

- **ENG-24** A `SampleSource` abstraction stays between voices and sample data, so disk streaming can be added later without touching voice or interpolator code.
- **MEM-01** **What gets loaded:** only sounds assigned to pads; all their layers and RRs; mics that are not purged. Decoding runs in the loader pool, one task per hit group, with all mics of the group in the same task (P-1).
- **MEM-02** **Storage format** in RAM (per-machine setting; all mics of a hit group always share it):

  | Format | Bytes/sample | Notes |
  |---|---|---|
  | Float32 (default) | 4 | Fastest |
  | Int24 packed | 3 | −25 %; bit-exact for 24-bit sources |
  | Int16 + TPDF dither | 2 | −50 % "Eco"; dither applied once at load |

  The interpolator reads every format through one templated sample-fetch (conversion on read); voice logic is not duplicated per format.
- **MEM-03** **Estimate before load:** before a kit or sound is loaded, the exact requirement (frames × channels × bytes + interpolation margins) is computed from the manifest alone, without reading audio.
- **MEM-04** **Budget:** process-wide (shared by all instances), default 50 % of physical RAM (minimum 1 GB), user-settable. The status bar shows used/budget; Settings shows a breakdown per pad and per mic.
- **MEM-05** **Over budget, editor open:** a non-modal dialog offers: load anyway (up to the hard limit) · switch to a compact format · purge mics that are at 0 % on every pad · keep only N RRs per layer · cancel.
- **MEM-06** **Over budget, no editor open** (e.g. a session loading): load anyway while under the hard limit (85 % of physical RAM). Above it, apply the user's saved over-budget policy (default: reduce to 2 RRs per layer, then Int16). Show a banner when the editor opens. Velocity layers are never dropped silently (a missing layer is clearly audible, a missing RR barely).
- **MEM-07** **Allocation failure:** every loader allocation is checked and `std::bad_alloc` is caught in the loader. A failed hit group marks its pad **partially loaded** and the fallbacks of MEM-09 take over. Never a crash, never a blocked audio thread.
- **MEM-08** **Kit switch peak:** old and new kit coexist briefly. The estimate counts shared sounds once and includes the transition peak. Loading proceeds pad by pad; old sounds are released as soon as no voice and no snapshot uses them (ENG-30).
- **MEM-09** **Fallbacks** while loading or after a partial failure (realtime only): missing RR → another loaded RR of the same layer; missing layer → nearest loaded layer (prefer the softer one), velocity gain unchanged; missing mic → absent (blend renormalises); nothing loaded → note ignored. Offline render waits instead (ST-09).
- **MEM-10** **Prefault:** after filling a buffer, the loader touches every page once so the OS has committed it before playback. Warn when total usage exceeds 70 % of physical RAM (paging/compression causes dropouts). No `mlock`/`VirtualLock` (needs privileges).
- **MEM-11** **Purge** (MXR-06) is manual only. A purged mic whose weight or VCA is raised (including by automation) stays silent, and its strip shows a "purged — click to load" badge. There is no automatic purge, because it would break automation.
- **MEM-12** **Shared cache** across instances (LIB-11) with process-wide accounting. Logic hosts Rosetta/out-of-process AUs in separate processes, so sharing is per process.
- **MEM-13** **High sample rates and long files:** memory grows linearly with sample rate and length. The Import Wizard shows projected RAM per kit at the chosen target rate and suggests 48 kHz consolidation for 96/192 kHz sources (§6.10). Files longer than 60 s are flagged at import (QA-15).
- **MEM-14** **Library changed after import:** on load, size and mtime are compared with the manifest fingerprint (LIB-17). A mismatch marks the sound "changed — re-import recommended"; it still loads if the header is valid. Truncated or corrupt files follow MEM-07.
- **MEM-15** **Library offline** (external or network drive unplugged): pads show "missing", kit state is kept, relink via LIB-12. Slow drives only affect load time, never playback.
- **MEM-16** **Load order and speed:** pads that were triggered most recently load first, then by pad index. Target ≥ 500 MB/s of decoded audio from NVMe. Progress per pad.

### 7.8 Snapshots & memory reclamation

- **ENG-29** All non-parameter kit state needed by the audio thread (pad → SoundData, layer zones, overrides, offsets, polarity, routing, choke, polyphony, MIDI map…) lives in an immutable `KitSnapshot`. The message thread builds a new snapshot on every edit and publishes it with an atomic pointer swap. The audio thread picks it up at block start.
- **ENG-30** Old snapshots and unloaded `SoundData` are **never freed on the audio thread**. Each `SoundData` has an atomic active-voice counter (incremented/decremented on the audio thread — RT-safe). A reclaimer on the message thread (timer, 4 Hz) frees retired objects only when retired, unreferenced by the current snapshot, and the counter is 0.
- **ENG-31** Changing a pad's sound while it is ringing: existing voices finish on the old `SoundData`; new notes use the new one.

---

## 8. Velocity system

This implements "per MIDI trigger, the velocity chooses which sample plays: soft or hard".

### 8.1 Velocity curve

- **VEL-01** Per pad (with a global default): `v' = vMin + (vMax − vMin) · x^e`, where `x = (v − 1) / 126`, `e = 4^(−k)`, curve `k ∈ [−1, +1]` (UI: −100 "hard" … 0 linear … +100 "soft").
- **VEL-02** **Fixed velocity** option (all notes play as velocity *n*).

### 8.2 Layer zones

- **VEL-03** Each pad has a zone map: boundaries `1 = b0 < b1 < … < bL = 128`; layer *i* plays when `b_i ≤ v' < b_{i+1}`. Default zones come from the sound's `velRange` values; fallback equal splits.
- **VEL-04** Zones are editable by dragging boundaries in the Velocity × Mic map (§14.4.2), with numeric entry, and a **Reset to library** command.
- **VEL-05** Layers can be **disabled**; a disabled layer's range is absorbed by its neighbour(s) (split at the midpoint), so "only play hard samples" is two clicks.
- **VEL-06** **Layer lock**: all velocities play one chosen layer (velocity still controls gain per §8.3).

### 8.3 Velocity → gain

- **VEL-07** Intra-layer dynamics `Z` (0–12 dB, default = sound's `interLayerStepDb`, fallback 4 dB): within a zone `[lo, hi]`, `t = (v' − lo) / (hi − lo)`, `gainDb = −Z · (1 − t)`. This smooths the step between layers instead of double-counting the dynamics already in the recordings.
- **VEL-08** Extra velocity range `R` (0–24 dB, default 0): `gainDb += −R · (1 − v'/127)` for users who want more dynamics overall.

### 8.4 Round robin

- **VEL-09** Modes per pad: **Cycle** (default), **Random (no immediate repeat)**, **Off** (always RR 1).
- **VEL-10** Counters are per (pad, layer). PRNG is a seeded xorshift; seed = hash(padIndex, layerIndex, kitSeed).
- **VEL-11** Counters and PRNG reset on transport start (play-head `isPlaying` false → true) when **Reset RR on play** is on (default on), so bounces are reproducible. Also reset on kit load.
- **VEL-12** All mics of the hit always use the same RR (inherent in P-1).

### 8.5 Velocity layer crossfade (Should, default **off**)

- **VEL-13** Crossfade width `X` (0–32 velocity steps) centred on each boundary. In the overlap both layers play with equal-power gains, each with its own mic blend.
- **VEL-14** When enabled, hit-onset normalisation (§10.6) is forced on for that pad, and the UI shows: *"Crossfading plays two different takes at once. This can cause flamming or phasing on drums."*

### 8.6 Per-layer mic blend

- **VEL-15** Each layer of each pad is either **Inherit** (uses the pad blend, default) or **Override** (has its own blend weights). See §9.5.

---

## 9. Mic blend system

This implements "per sample, under each velocity, choose how much of each mic ends up in the mix".

### 9.1 Blend modes

- **MIX-01 Linked (default)** — weights are shown as percentages that always sum to 100 % (e.g. 100 % CND; 50 % RIB + 50 % DYN). Overall loudness is held constant by the blend law; the pad fader sets the level.
- **MIX-02 Free** — each mic has an independent fader (−∞ … +6 dB). No normalisation, no compensation. For users who want to "add more ribbon on top".

### 9.2 Linked-mode normalisation (automation-safe)

- **MIX-03** Parameters store **raw** weights `r_m ∈ [0, 1]` (one automatable parameter per pad per mic slot). The DSP computes effective weights `w_m = r_m / Σ r` over the mics available on the sound (LIB-01). If `Σ r = 0` the pad is silent.
- **MIX-04** Because normalisation happens in the DSP, host automation of a single mic parameter never fights the others (no parameter feedback loops).
- **MIX-05** When the user drags mic *m* to target `t %` in the GUI, the editor sets `r_m` and rescales the other raws so their shares keep their mutual ratio and sum to `1 − t`. If all others are 0, the remainder is split equally. All affected parameters are changed inside one gesture (`beginChangeGesture` … `endChangeGesture` per parameter).

### 9.3 Blend laws (Linked mode)

`a_m` = amplitude applied to mic *m* (before trim, VCA, polarity):

| Law | Formula | Behaviour | Use when |
|---|---|---|---|
| **Linear** | `a = w` | Level-constant for perfectly coherent (aligned, similar) mics; −3 dB dip at 50/50 for uncorrelated mics | Aligned, very similar mics |
| **Equal power** | `a = √w` | Power-constant for uncorrelated mics; +3 dB bump at 50/50 for coherent mics | Very different mics/rooms |
| **Compromise** | `a = w^0.75` | ±1.5 dB worst case either way | Fallback when no covariance data |
| **Smart** (default) | `a = w · g(w)` with `g` from §9.4 | Loudness held within ±1 dB for any blend, using measured mic correlation | Whenever covariance data exists |

### 9.4 Smart blend (loudness-compensated)

Let `C` be the normalised covariance matrix of the K-weighted, trimmed, polarity-corrected, aligned mic signals for the active layer (from `sound.json`, LIB-06). With linear weights `w`:

```
P(w)  = wᵀ · C · w                    (relative output power of the blend)
P_ref = 1                             (single mic at 100 %, after trim)
g(w)  = clamp( sqrt(P_ref / P(w)), 0.5, 2.0 )     (±6 dB max)
```

- Perfectly correlated mics (`C` all ones): `P = (Σw)² = 1` → `g = 1` (no change).
- Uncorrelated mics at 50/50: `P = 0.5` → `g = √2` (+3 dB), as needed.
- **MIX-06** `g` is computed **on the audio thread once per block** (and per sub-block after a parameter-relevant event) from the current weights and the `C` held in the snapshot. With N ≤ 8 this is at most 64 multiply-adds and one `sqrt` — RT-safe, and it follows host automation of mic weights exactly. Smoothed per ENG-02.
- **MIX-07** When the user changes alignment or polarity away from library values, the **analysis thread recomputes `C`** for that pad from the reference-layer audio in RAM (window: onset → onset + 300 ms, K-weighted). Until finished, the previous `C` stays in use.
- **MIX-08** Smart compensation applies in Linked mode only. Mic VCAs and Free mode are never compensated.

### 9.5 Gain hierarchy

```
cellGain(p, L, m) = trim(sound, m)                    library calibration (fixed)
                  · blendAmp(p, L, m)                 pad blend, or layer override if L is in Override
                  · smartComp(p, L)                   Linked mode + Smart law only
                  · micVCA(m)                         global mic fader (dB)
                  · polarity(p, m)                    ±1
                  · soloMute(p, m)                    0/1, ramped (§11.4)
```

- **MIX-09** Layer overrides store their own raw weights (non-automatable kit state). Copy commands: *Copy pad blend → layer*, *Copy layer → all layers*, *Reset layer to Inherit*.
- **MIX-10** Blend copy commands at pad level: *Copy blend to all pads*, *… to pads of same category*, *Paste blend*.

### 9.6 Blend pad (macro controller)

- **MIX-11** The blend pad writes raw weights; faders and blend pad always show the same state.
  - 1 mic: hidden.
  - 2 mics: horizontal crossfader.
  - 3 mics: triangle with **barycentric coordinates** — corners = 100 % of one mic, edge midpoints = 50/50 of two mics (exactly the client's examples), centre = 33/33/33.
  - 4–8 mics: regular polygon with **mean-value coordinates** (corners = 100 %, edge midpoints = 50/50 of neighbours, centre = equal).
- **MIX-12** Double-click a corner = 100 % that mic. Shift-drag = constrain to the nearest edge (two-mic blend). The puck shows the resulting percentages live.

---

## 10. Phase & timing integrity

### 10.1 Why this section exists

Mics that hear the same hit from different distances receive it at different times. Summing two equal signals offset by Δt creates notches at `f = (2k + 1) / (2·Δt)`: 1 ms offset (≈ 34 cm path difference) → notches at 500 Hz, 1.5 kHz, 2.5 kHz… That is comb filtering, and it is the main risk of a mic-blend product. Additional risks: polarity flips (e.g. figure-8 ribbons, bottom mics), files cut individually during editing, sample-rate conversion done differently per mic, and processing that adds latency to only some mics.

### 10.2 Guarantees (engine)

| ID | Guarantee |
|---|---|
| PH-01 | All mic streams of a voice share one read position, one increment, one interpolator configuration, one envelope and one set of fades (P-1, ENG-05, ENG-18). |
| PH-02 | No per-mic processing that changes phase or latency inside the voice. Trim, blend, VCA and polarity are pure scalars. |
| PH-03 | Sample-rate conversion and tuning are part of the shared interpolation (ENG-09/10) → relative mic timing is preserved at every host sample rate and tuning. |
| PH-04 | Alignment is applied as a start offset in **source** samples, so it scales correctly with tuning and sample-rate conversion. |
| PH-05 | Pad start offset, onset normalisation and choke/steal fades are applied to the voice, never to individual mics. |
| PH-06 | The plugin reports **0 latency**. Any future per-channel processing MUST be zero-latency or latency-matched across all mics of a pad. |

### 10.3 Alignment modes (per pad)

- **PH-07** **As recorded** — offsets 0; the natural time-of-arrival (more "depth", possible comb filtering).
- **PH-08** **Library aligned** (default per `library.json`) — uses `alignSamples` from `sound.json` (measured at import, reviewable by the user).
- **PH-09** **Custom** — user offsets per mic, range ±5 ms, resolution 0.01 sample, shown in ms and samples.
- **PH-10** Implementation: the mic that arrives later gets a **positive start offset** (its first samples — before the sound arrived — are skipped). This advances it without latency and without delaying the onset of the earliest mic. A user-requested delay (negative offset) reads before sample 0, which yields zeros (ENG-10 margin). Fractional parts are handled by the interpolator.

### 10.4 Polarity

- **PH-11** Per pad per mic polarity toggle (Ø), default from `calibration.polarity`. Also a per-pad Ø on the mixer strip (flips the whole pad).

### 10.5 Auto-align algorithm (import analysis + Align view)

For each mic *m* vs the reference mic *r*:

1. Choose hits: loudest layer, all RRs (Align view: the currently selected layer, or "all layers").
2. Window `[onset − 2 ms, onset + 30 ms]`; band-pass 80 Hz–5 kHz using **zero-phase** filtering (forward-backward; analysis only, never applied to playback audio).
3. FFT cross-correlation, search lags within ±5 ms.
4. Pick the lag with maximum **|xcorr|**; the **sign** of that peak gives polarity.
5. Refine to sub-sample by parabolic interpolation around the peak.
6. Confidence = |peak| / √(E_r · E_m). If confidence < 0.3 (e.g. distant room mic), don't apply; mark "low confidence".
7. Report the median lag over all hits plus spread (feeds QA-02).

- **PH-12** Align-by option: **Correlation** (default — maximises low/mid coherence) or **Transient onset** (aligns detected onsets).

### 10.6 Hit-onset normalisation ("Tight timing", Should)

- **PH-13** When on, every hit starts at `onsetSample − preRoll` (pre-roll default 1 ms), so soft and hard layers and all RRs have identical timing feel. The offset is applied to the voice (all mics equally, PH-05).

### 10.7 Monitoring tools

- **PH-14** Align view (§14.4.4): waveform overlay of all mics for the first 0–30 ms, offsets, polarity, per-mic correlation vs reference, sum trace, A/B between As recorded and Aligned.
- **PH-15** Mic solo across the kit (solo a Mic VCA) for quick phase checks.
- **PH-16** Master correlation meter (L/R Pearson over 300 ms, −1…+1).

### 10.8 Library-side rules

See §6.8 (QA-01…QA-18). Import validation catches editing-induced phase problems and repairs them with per-hit corrections (LIB-16) before a user can hear them.

### 10.9 Phase rotation (Could, v1.1)

- **PH-17** Per mic phase rotation 0–180° using `y = cos φ · x + sin φ · H{x}`, where `H{x}` (Hilbert transform) is **precomputed at load time** via FFT for mics where rotation is enabled. At playback this is two gains → zero latency, smoothly automatable. Cost: 2× RAM for that mic. Useful when mics differ in phase response, not just in time.

---

## 11. Virtual mixer

### 11.1 Channels

| Channel | Count | Controls |
|---|---|---|
| **Pad channel** | 16 | Name, colour, icon · Output routing (Main, Aux 2–16) · Mic rack (per-mic blend sliders + Ø, mirrors §9) · Pan · Width (stereo content only) · Ø (whole pad) · Mute · Solo · Fader · Stereo peak/RMS meter · Clip LED |
| **Mic VCA** | 1 per used mic slot (max 8) | Name/colour from library · Fader · Mute · Solo · Purge (unload from RAM) |
| **Master** | 1 | Fader · Stereo peak/RMS meter · Correlation meter · (Should) momentary LUFS · Clip LED |

### 11.2 Pan, width, mono/stereo

- **MXR-01** Pad channel keeps two internal sums: `monoSum` (mono mics) and `stereoSum` (stereo mics). `out = pan(monoSum) + balance(stereoSum)`, then width on the stereo result.
- **MXR-02** Pan law for mono content: constant power, −3 dB centre (Settings: 0 / −3 / −4.5 / −6 dB).
- **MXR-03** Balance for stereo content: centre = unity, opposite side attenuated with a sine/cosine curve.
- **MXR-04** Width: M/S, 0–200 % (100 % = unchanged). Hidden on pads without stereo content.

### 11.3 Mic VCA & purge

- **MXR-05** Mic VCA faders scale mic *m* on every pad (ENG-01).
- **MXR-06** **Purge**: unloads that mic's audio from RAM for all pads (with confirmation if any pad uses it above 0 %). Purged mics are greyed out everywhere and treated as absent (LIB-01).

### 11.4 Mute / solo matrix

- **MXR-07** Solo-in-place on two independent dimensions: a cell `(p, m)` is audible iff
  `!padMute(p) && !micMute(m) && (noPadSolo || padSolo(p)) && (noMicSolo || micSolo(m))`.
- **MXR-08** Mute/solo changes ramp over 5 ms. Alt/Option-click on a solo = exclusive solo.

### 11.5 Multi-output routing

- **MXR-09** Bus layout: Main (stereo; mono accepted) + 15 stereo aux outputs, aux buses disabled by default and enabled by the host.
- **MXR-10** A pad routed to Aux *k* is removed from Main. Master fader affects Main only.
- **MXR-11** If the host has not enabled Aux *k* (common in both Logic and FL until the user picks a multi-out configuration), pads routed there **fall back to Main**; the routing selector shows a warning icon ("Aux 5 not active in host → playing on Main").
- **MXR-12** Each aux output is named in the bus layout (`"Aux 2"`…) and, where the host supports it, shows the pad name.

### 11.6 Metering

- **MXR-13** Peak: instant attack, 1 s hold, 20 dB/s fall. RMS: 300 ms window. Scale −60 … +6 dBFS with ticks at 0, −6, −12, −18, −24, −36, −48. Clip LED latches above 0 dBFS until clicked.
- **MXR-14** The audio thread writes per-channel peak/RMS accumulators into atomics; the GUI reads and resets them at frame rate. No locks, no FIFOs of audio data for meters.

### 11.7 Fader & value conventions

- **MXR-15** Fader taper: −∞ at bottom, 0 dB at 75 % travel, +12 dB at top (pad/master), +6 dB (mic Free mode). Values shown with 0.1 dB resolution.
- **MXR-16** Pan −100 (L) … 0 (C) … +100 (R). Mic blend in Linked mode 0–100 %.

---

## 12. Parameters & automation

- **PAR-01** All automatable parameters live in one `AudioProcessorValueTreeState`, created once in the processor constructor. The parameter **count and order never change at runtime**.
- **PAR-02** IDs use `juce::ParameterID { "<id>", <versionHint> }`. Version hint 1 for all v1 parameters. IDs are frozen (P-6).
- **PAR-03** ID scheme: `pad{01..16}_{name}`, `pad{01..16}_mic{1..8}`, `mic{1..8}_{name}`, `master_{name}`. Mic slot *n* is slot *n* of the kit's mic slot table (LIB-14), not a fixed library mic.
- **PAR-04** Parameters are grouped with `AudioProcessorParameterGroup` (one group per pad, one for mics, one for master) so Logic's and FL's automation menus stay navigable.
- **PAR-05** Display names: generic by default ("Pad 2 Mic 3"); **Should**: dynamic names ("Snare · Dynamic") via `getName()` + `updateHostDisplay(ChangeDetails().withParameterInfoChanged(true))` where hosts honour it.
- **PAR-06** Unused mic slots (kit uses fewer mics) remain present but inert; their names show "(unused)".
- **PAR-07** Structural state (sound assignment, zones, overrides, offsets, polarity, choke, routing, MIDI map, modes) is **not** automatable; it lives in the kit ValueTree (§13).

Full list: Appendix A (313 parameters).

---

## 13. State, presets, settings

### 13.1 Project state (host session)

- **ST-01** `getStateInformation` writes: `schemaVersion`, plugin version, library ids + versions, mic slot table, APVTS state, kit ValueTree, editor size/scale. Serialised as XML → `copyXmlToBinary`. **Never** sample data.
- **ST-02** `getStateInformation` MUST be fast (< 5 ms) and allocation-tolerant: FL Studio calls it often.
- **ST-03** `setStateInformation` may arrive before `prepareToPlay` and on a non-message thread: it parses, posts the kit to the message thread, and triggers asynchronous loading. It never blocks on file I/O.
- **ST-04** Schema migrations: `state/Migration.cpp` upgrades any older `schemaVersion` step by step; tested with stored fixtures (T-MIG).

### 13.2 Presets

| Type | Extension (placeholder) | Content |
|---|---|---|
| Kit | `.dbkit` | Everything: pads, sounds, zones, blends, overrides, alignment, mixer, MIDI map |
| Mix | `.dbmix` | Mixer + mic VCAs + blends (applies to any kit, matched by pad index) |
| Blend | `.dbblend` | One pad's blend incl. layer overrides (applies to any pad with matching mic IDs) |

- **ST-05** Presets are XML, human-readable, with `schemaVersion`. User preset folder: `Documents/<Company>/<Product>/Presets/…`; **starter kits** ship inside the plugin and contain **no audio**: pad layout and names, GM or chromatic note map, choke groups, mixer defaults. The user drags sounds onto them, or uses **Auto-fill from library** (the first sound of the matching category per pad, e.g. *Snare* on the snare pad).
- **ST-06** Preset browser in the header: prev/next, dropdown with folders, Save / Save As, "modified" indicator.
- **ST-07** `getNumPrograms()` returns 1 (avoids host program-list quirks); presets are handled inside the plugin.

### 13.3 Loading & offline render

- **ST-08** Kit loads are asynchronous with progress per pad. Notes for pads that are still loading use the fallbacks of MEM-09 (realtime).
- **ST-09** In **offline render** (`isNonRealtime()`), if loads are pending, `processBlock` waits on a loader-complete event (timeout 30 s) before rendering. This is the one allowed wait, because a bounce with missing hits is worse than a slow bounce. Documented in DECISIONS.md.
- **ST-10** Undo/redo (`juce::UndoManager`) for all kit edits and GUI-initiated parameter changes, 100 steps. Buttons in the header (host shortcuts often swallow Ctrl/Cmd+Z).

### 13.4 Global settings (per machine, not per project)

File: Windows `%APPDATA%\<Company>\<Product>\settings.json`; macOS `~/Library/Application Support/<Company>/<Product>/settings.json`.

Contents: libraries folder and registry (LIB-20), memory budget, RAM storage format, over-budget policy (§7.7), import profile folder, max voices, realtime/offline interpolation quality, default GUI scale, note-name convention (C3 = 60 / C4 = 60 / C5 = 60 — FL Studio labels MIDI 60 as C5, Logic as C3), steal fade time, default velocity curve, "Reset RR on play".

- **ST-11** Settings writes are atomic (write temp + rename) and safe with multiple plugin instances (file lock or last-writer-wins with re-read on change).

---

## 14. GUI specification

### 14.1 General

- **GUI-01** Default size 1280 × 800 logical px; minimum 1000 × 640; freely resizable (layout reflows) plus scale presets 75/100/125/150/200 %. Size is remembered per instance (state) and as a global default.
- **GUI-02** All drawing is vector (JUCE `Graphics`, `Path`, SVG `Drawable`s). Any bitmap asset is supplied at 2×. No OpenGL (deprecated on macOS; JUCE uses Direct2D on Windows automatically).
- **GUI-03** Editor opens in < 250 ms; no file I/O in the editor constructor. The editor can be opened/closed repeatedly with no leaks or dangling listeners.
- **GUI-04** Meters and animations driven by one `VBlankAttachment` (or one 60 Hz timer) per editor, not one timer per component. Static backgrounds use `setBufferedToImage(true)`.
- **GUI-05** The GUI never touches engine objects directly: parameters through attachments, kit edits through the ValueTree/UndoManager, live data (meters, active layer flashes, voice count) through atomics/FIFOs.
- **GUI-06** Accessibility: JUCE accessibility handlers on all controls (title, value, role), logical keyboard focus order, text contrast ≥ 4.5:1, mic identity never conveyed by colour alone (always a label).
- **GUI-07** Tooltips on every control (500 ms delay, toggleable); the bottom status bar mirrors the hovered control's help text.

### 14.2 Design system

| Token | Value | Use |
|---|---|---|
| `bg/0` | `#111317` | Window background |
| `bg/1` | `#181B20` | Panels |
| `bg/2` | `#20242B` | Raised controls, strips |
| `line` | `#2C313A` | Dividers, outlines |
| `text/primary` | `#E7E9EC` | |
| `text/secondary` | `#9AA3AE` | Labels, units |
| `accent` | `#F2A93B` | Selection, active state, brand (replace with client brand colour) |
| `mic/1…8` | from `library.json` (fallback `#4FC3F7`, `#FFB74D`, `#F06292`, `#81C784`, `#BA68C8`, `#4DD0E1`, `#FFD54F`, `#90A4AE`) | Mic identity everywhere (faders, blend pad, stacked bars, waveforms) |
| `meter` | green `#4CAF50` → yellow `#FFC107` (−18 dBFS) → red `#F44336` (−3 dBFS) | Meters |

- Typography: Inter (OFL licence) embedded via BinaryData; sizes 11 / 13 / 15 / 20 px; tabular numerals for values.
- Spacing on a 4 px grid; corner radius 6 px; 1 px lines.
- Motion: pad hit flash 120 ms decay; view transitions ≤ 150 ms; nothing animates while idle.
- Custom `LookAndFeel` (`gui/DrumBlendLookAndFeel`) implements all JUCE widget drawing; colours only from `gui/Theme.h`.

### 14.3 Global layout

```
+--------------------------------------------------------------------------------------------------------+
| [LOGO]  < Kit: "Studio A - Vintage" * >  [Save]  [Undo][Redo]   ( KIT | MIXER | ALIGN | BROWSER )   [⚙] |
|                                                         CPU 4%  Voices 12/128  RAM 1.2 GB   Master ▮▮▮▯ |
+--------------------------------------------------------------------------------------------------------+
|                                                                                                        |
|                                    ACTIVE VIEW (Kit / Mixer / Align / Browser)                          |
|                                                                                                        |
+--------------------------------------------------------------------------------------------------------+
| Status: Library OK · Loading Pad 7 (64%) · Warnings: 0 · MIDI ● · hovered-control help text       |
+--------------------------------------------------------------------------------------------------------+
```

### 14.4 Views

#### 14.4.1 Kit view

```
+-------------------------------+------------------------------------------------------------------------+
| PADS                          |  PAD 2 · SNARE · "Brass 14x6.5 Center"                     [Browse...] |
| +------+------+------+------+ |  +-- VELOCITY x MIC MAP --------------------+    +-- MIC BLEND -------+|
| |BELL  |CRSH2 |CHINA |SPLSH | |  | 127 ┬ L5 ff [■■■■■■□□□□] override  ◄ 112 |    |        CND         ||
| | F2   | A2   | E2   | G2   | |  |     ├ L4 f  [■■■■■□□□□□] inherit         |    |        /\          ||
| +------+------+------+------+ |  |     ├ L3 mf [■■■■■□□□□□] inherit         |    |       /  \         ||
| |TOM M |TOM H |CRASH |RIDE  | |  |     ├ L2 p  [■■■■■■■□□□] override        |    |      / ●  \        ||
| | A1   | C2   | C#2  | D#2  | |  |   1 ┴ L1 pp [■■■■■■■■□□] override        |    |     /      \       ||
| +------+------+------+------+ |  | drag boundaries · click layer to edit    |    |  RIB ------ DYN    ||
| |HH CL |HH PD |HH OP |TOM L | |  +------------------------------------------+    |                    ||
| | F#1  | G#1  | A#1  | F1   | |   Curve [~graph~]  Dyn 4 dB  Range 0 dB          | CND ▮▮▮▮▮▯ 60% Ø   ||
| +------+------+------+------+ |   Layer lock [off]  RR [Cycle]  XFade [off]      | RIB ▮▮▯▯▯▯ 15% Ø   ||
| |KICK  |SNARE*|RIM   |CLAP  | |                                                  | DYN ▮▮▮▯▯▯ 25% Ø   ||
| | C1   | D1   | C#1  | D#1  | |  +-- PLAYBACK --------------------------------+  | Mode [Linked]      ||
| +------+------+------+------+ |  | Tune  Fine  Start  Attack  Hold  Decay     |  | Law  [Smart]       ||
|                               |  | Trigger [One-shot]  Choke [2]  Poly [8]    |  | Editing: Pad / L5  ||
| click = audition              |  | Output [Main]  Align [Library]  Tight [on] |  +--------------------+|
| (vertical position = velocity)|  +--------------------------------------------+                        |
| drag a sound from Browser     |                                                                        |
| right-click: MIDI learn,      |                                                                        |
| copy/paste, colour, clear     |                                                                        |
+-------------------------------+------------------------------------------------------------------------+
```

- **GUI-10** Pads show name, MIDI note (per note-name convention), colour, loading/missing state, and flash on trigger (brightness ∝ velocity).
- **GUI-11** Click auditions with velocity from the vertical click position (top = 127). Selection follows the clicked pad. Arrow keys move the selection when the editor has focus.

#### 14.4.2 Velocity × Mic map (centrepiece)

This is the visual answer to the client's model "velocity picks the sample, then per velocity pick the mic mix".

- **GUI-12** Vertical axis 1–127; one row per layer, height proportional to its velocity range. Draggable boundaries (snap to integers, Shift = fine, numeric entry on double-click).
- **GUI-13** Each row shows a **stacked colour bar** of the effective mic blend for that layer (mic colours, % labels when wide enough). Inherited rows are dimmed; overridden rows are full colour with an "override" tag.
- **GUI-14** Clicking a row makes the Mic Blend panel edit that layer ("Editing: Pad / L5"). Clicking the pad header returns to the pad blend. Toggle per row: Inherit ↔ Override.
- **GUI-15** Live feedback: incoming velocity shows as a marker line (with value), and the row that played flashes. Disabled layers are hatched; layer-lock shows a padlock on the locked row.
- **GUI-16** Velocity curve editor: small graph (input → output velocity) with the curve handle; fixed-velocity toggle; vMin/vMax handles.

#### 14.4.3 Mixer view

```
+--------------------------------------------------------------------------------------------------------+
| PAD CHANNELS (scroll ◄►)                                                        | MIC VCAs     | MASTER |
| KICK   SNARE  RIM   HH-C  HH-O  HH-P  TOM1  TOM2  TOM3  CRASH  RIDE  ...       | CND RIB DYN  |        |
| [Main] [Main] [A3] [A4]  ...                         output routing           |              |        |
| ▾mic   ▾mic   ...    (expandable mic rack: per-mic mini sliders + Ø)          |              | corr   |
|  C ▮▮▮  C ▮▮                                                                   |              | -1 · +1|
|  R ▮    R ▮▮▮                                                                  |              |        |
|  D ▮▮   D ▮                                                                    |              | LUFS   |
| pan ◯  pan ◯  ...                                                              |              | -14.2  |
| wid ◯  (stereo only)                                                           |              |        |
| [Ø][M][S] ...                                                                  | [M][S][P]    | [M]    |
|  ║▮      ║▮     fader + stereo meter                                           |  ║  ║  ║     |  ║▮▮   |
|  ║▮      ║▮                                                                    |  ║  ║  ║     |  ║▮▮   |
| -2.1   +0.0     value                                                          | 0.0 -3 -inf  | -0.5   |
| ■ KICK ■ SNARE  name + colour chip                                             |              |        |
+--------------------------------------------------------------------------------------------------------+
```

- **GUI-20** Strip width 64 px (narrow mode 48 px); horizontal scroll when strips overflow; Mic VCA and Master sections are pinned (never scroll away).
- **GUI-21** The mic rack in each pad strip is a second view of the same parameters as the Mic Blend panel (always in sync). Collapsible globally.
- **GUI-22** Fader interactions: drag; Shift-drag fine; double-click or Alt/Option-click = reset to default; Ctrl/Cmd-click = type value; mouse wheel = 0.5 dB steps; right-click = context menu (MIDI learn, reset, copy/paste value).
- **GUI-23** Selecting a strip selects the pad in the Kit view (shared selection model).

#### 14.4.4 Align view (phase)

```
+--------------------------------------------------------------------------------------------------------+
| Pad [SNARE ▾]  Layer [L4 f ▾ | All]  RR [1 ▾]   Mode ( As recorded | Library | Custom )  Ref mic [CND ▾] |
| [Auto-align]  Align by [Correlation ▾]  [Reset to library]   Zoom 0–30 ms ◄──►    [A/B: aligned ↔ raw] |
+--------------------------------------------------------------------------------------------------------+
| CND (ref)  ~~~/\/\/\~~~~~~~~~~~~~~~~~~~~~~~~~   Ø [ ]   offset  +0.000 ms  (  +0.0 smp)   corr 1.00   |
| RIB        ~~~~~/\/\/\~~~~~~~~~~~~~~~~~~~~~~~   Ø [x]   offset  +0.444 ms  ( +21.3 smp)   corr 0.86   |
| DYN        ~~~~/\/\/\~~~~~~~~~~~~~~~~~~~~~~~~   Ø [ ]   offset  +0.096 ms  (  +4.6 smp)   corr 0.93   |
| SUM (blend)~~~/\/\/\~~~~~~~~~~~~~~~~~~~~~~~~~                                                           |
|  (drag a waveform horizontally to change its offset; Shift = sub-sample)                               |
+--------------------------------------------------------------------------------------------------------+
| [▶ Audition sum]  [▶ Ref only]   Smart-blend gain: +1.2 dB   Low-confidence warnings: none              |
+--------------------------------------------------------------------------------------------------------+
```

- **GUI-30** Waveforms come from the sample data in RAM (analysis thread renders thumbnails); overlay mode and stacked mode.
- **GUI-31** Correlation readout per mic vs reference at the current offsets (zero lag, window 0–30 ms after onset). Values < 0 shown in red with a "polarity?" hint.
- **GUI-32** Any change in this view switches the pad to Custom mode (with one-click "Reset to library").
- **GUI-33** A/B toggles between the current alignment and As recorded on the audition, level-matched.

#### 14.4.5 Browser view

- **GUI-40** Left: categories (Kick, Snare, Toms, Hi-hat, Cymbals, Perc…) and tag filters. Centre: searchable list (name, category, tags, layers, RR, mics). Right: preview panel — velocity slider/buttons per layer, mic toggles (preview a single mic or the current blend), play button, waveform.
- **GUI-41** Load by drag-and-drop onto a pad, by double-click (loads to selected pad), or "Load to pad ▾".
- **GUI-42** Preview plays through a dedicated preview voice on the Main bus at a fixed −6 dB trim, interrupted by the next preview.
- **GUI-43** Option "Keep pad blend when swapping sound" (default on): blend, alignment mode and mixer settings stay when another sound is loaded onto a pad.

#### 14.4.6 Settings panel (⚙, overlay)

Library locations (add / remove / rescan / relink), memory budget + usage breakdown, RAM storage format, over-budget policy, max voices, interpolation quality (realtime/offline), steal fade, note-name convention, MIDI channel, default GUI scale, tooltips on/off, "Reset RR on play", About (versions, licences).

#### 14.4.7 Import Wizard

- **GUI-50** Opened from the first-run screen (GUI-57), the Browser (**Import…**), the library manager, or by dropping a folder onto the editor. Full-editor overlay with a step bar *Source › Map › Mics › Layers › Validate › Analyse › Review › Write*, Back/Next, and per step a summary of errors and warnings. Works at the minimum editor size. Closing the wizard offers to save the session (IMP-05).
- **GUI-51** **Map:** pattern editor with tokens `{sound}` `{mic}` `{layer}` `{rr}` `{category}` `{ignore}` and literal separators, plus a regex mode. Live preview table (file → parsed fields); unmatched files highlighted; multi-select bulk edit.
- **GUI-52** **Mics:** detected tokens with file counts on the left; mic cards on the right (name, short name, colour, kind, mono/stereo, default weight, reference, include). Tokens are dragged onto cards to create aliases or onto each other to build stereo pairs. Optional "Map to existing mic set".
- **GUI-53** **Layers:** per sound or as a template. Loudness scatter plot (x = hit, y = loudness) with draggable cluster bands; layer table (name, velocity range bar, hit count, RR count); Merge / Split / Exclude hit / Reorder by loudness; range-strategy selector with a 1–127 preview bar.
- **GUI-54** **Validate:** issue list grouped by check or by sound, severity icons, actions *Fix* / *Fix all* / *Exclude* / *Acknowledge*. Clicking an issue opens that sound in Review.
- **GUI-55** **Review:** sound list + waveform overlay per hit for all mics (Align-view style), play hit, solo mic, editable values (trim, offset, polarity, confidence, corrections), sound × mic availability matrix.
- **GUI-56** **Write:** output mode, target folder, format, target sample rate, projected disk size and RAM per kit, Save profile, Start. Progress with cancel; link to the report at the end.
- **GUI-57** **First run / no library:** the Kit view and Browser show an empty state with one primary action **Import your recordings** and a short explanation of what is needed (a folder with one audio file per mic per hit). Dropping a folder anywhere on the editor starts the wizard with that folder.
- **GUI-58** **Auto-detect:** on the Source step the wizard analyses file and folder names and proposes the token pattern, the mic tokens and the layer source, with a confidence indicator and the live preview. Built-in naming presets cover common schemes (`Sound_Mic_Vel_RR`, folder per mic, folder per velocity, numbered takes). The user only corrects what's wrong.
- **GUI-59** **Plain language:** every QA check has a short title, one sentence of explanation for musicians and a recommended action. Technical details (lags in ms, correlation values) are expandable. **Apply recommended fixes** handles all warnings in one click; errors always need an explicit choice.
- **GUI-60** **Quick path:** when auto-detection is confident and validation finds no errors, the wizard offers **Import with recommended settings** straight from the Source step (Analyse → Write). Every step stays reachable for review.

```
 Source › Map › [MICS] › Layers › Validate › Analyse › Review › Write          [Cancel] [Back] [Next]
 --------------------------------------------------------------------------------------------------
 Detected mic tokens                       Mic configuration (3 of max 8)
  C414    1 248 files  -> cond              (●) CND  Condenser  [close]  [mono]  100%  (ref)
  414        12 files  -> cond (alias)      (●) RIB  Ribbon     [close]  [mono]    0%
  R121    1 260 files  -> ribbon            (●) DYN  Dynamic    [close]  [mono]    0%
  SM57    1 260 files  -> dyn                [+ add mic / drop tokens here]
  Talk        3 files  -> (excluded)        Map to existing mic set: [ none ▾ ]
```

```
 Source › Map › Mics › [LAYERS] › Validate › Analyse › Review › Write
 Layer source: (•) Token {layer}  ( ) Folder  ( ) Loudness clustering         Apply to: [All sounds ▾]
 Token mapping: pp→1  p→2  mf→3  f→4  ff→5  [edit]                    Ranges: [Loudness-proportional ▾]
 Sound: SN_Brass14x65_Center ▾
  LUFS |                                  ● ● ● ●     L5 ff   RR 4   vel 101–127  ██████
   -10 |                        ● ● ● ●               L4 f    RR 4   vel  76–100  █████
   -20 |              ● ● ● ●                         L3 mf   RR 4   vel  51–75   ████
   -30 |    ● ● ● ●                                   L2 p    RR 4   vel  26–50   ████
   -40 | ● ● ● ●                                      L1 pp   RR 4   vel   1–25   ████
       +------------------------- hits ---          [Merge] [Split] [Exclude hit] [Order by loudness]
```

---

## 15. Real-time safety & performance

### 15.1 Real-time rules (audio thread)

- **RT-01** No heap allocation/deallocation, no `std::vector` growth, no `std::string`/`juce::String` creation, no `std::function` construction.
- **RT-02** No locks (`std::mutex`, `CriticalSection`, `SpinLock` included), no waiting on events (exception: ST-09 offline).
- **RT-03** No file, network, console or logging I/O. No `DBG` in release; a lock-free debug ring is allowed in debug builds.
- **RT-04** No freeing of shared objects (ENG-30).
- **RT-05** `juce::ScopedNoDenormals` at the top of `processBlock`.
- **RT-06** Handle any `numSamples` from 0 up to and beyond the prepared maximum (process in internal chunks if larger). Handle `prepareToPlay` being called repeatedly with different rates/sizes.
- **RT-07** CI job builds with Clang **RealtimeSanitizer** (`-fsanitize=realtime`, `[[clang::nonblocking]]` on the render path) on macOS and runs the engine tests under it. A test build also hooks global `operator new` to assert no allocation inside the render call.

### 15.2 Performance targets (Release, 48 kHz, 128-sample buffer)

| Scenario | Target |
|---|---|
| 32 voices × 3 mono mics, Standard quality, Apple M1 / Intel i5-8xxx | ≤ 8 % of one core |
| 128 voices × 3 mics | ≤ 25 % of one core |
| Idle (no voices), editor closed | ≤ 0.3 % |
| Editor open, Mixer view, meters active | ≤ 5 % CPU on GUI thread |
| Instantiate plugin (no samples) | ≤ 300 ms |
| Kit load, 16 pads, RAM mode, SSD | ≤ 3 s per GB |
| Memory overhead per instance (excl. samples) | ≤ 50 MB |
| Import validate + analyse | ≥ 20× realtime on 8 cores (1 h of total audio in ≤ 3 min) |
| Memory estimate vs. actual | within 1 % |

- **RT-08** Inner loops vectorised (`juce::FloatVectorOperations`, `juce::dsp::SIMDRegister`) where it matters; profile before optimising further. `Direct` interpolation path for unpitched pads.

---

## 16. Project structure, build, CI, signing, installers

### 16.1 Repository layout

```
drumblend/
  CMakeLists.txt
  cmake/                      # helper modules, version from git tag
  external/JUCE/              # git submodule, pinned to tag 9.0.6
  source/
    PluginProcessor.h/.cpp
    PluginEditor.h/.cpp
    engine/                   # Voice, MicStream, VoicePool, Interpolators, Envelope, VelocityMapper,
                              # RoundRobin, ChokeGroups, PadChannel, MixerEngine, Metering, MidiRouter
    library/                  # LibraryIndex, SoundData, SampleCache, SampleSource, SampleFormats, Loader, MemoryBudget
    import/                   # TokenParser, MicConfig, LayerConfig, Validators (QA-xx), Fixes, Analysis,
                              # Consolidator, ImportProfile, ImportSession, Report
    blend/                    # BlendModel, BlendLaws, SmartBlend (covariance), BlendPadGeometry
    phase/                    # AlignmentModel, AutoAlign (xcorr), Hilbert (v1.1)
    state/                    # Parameters, KitState, Snapshot, Presets, Migration, Settings, UndoBridge
    gui/                      # Theme, LookAndFeel, Strings, components/, views/ (Kit, Mixer, Align, Browser, Settings)
    util/                     # lock-free FIFO helpers, RT asserts, PRNG
  tools/drumblend-import/     # CLI (juce_add_console_app), shares import/, library/ and phase/ code
  tests/                      # Catch2 unit + DSP + state tests, fixtures (small synthetic library)
  resources/                  # fonts, SVG icons, starter kits (no audio)
  installer/
    windows/DrumBlend.iss     # Inno Setup
    macos/                    # pkgbuild/productbuild scripts, distribution.xml, entitlements
  .github/workflows/build.yml
  docs/SPEC.md (this file), docs/DECISIONS.md, docs/HOST_TESTS.md
```

### 16.2 CMake essentials

```cmake
cmake_minimum_required(VERSION 3.25)
project(DrumBlend VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # static CRT, no VC++ redist

add_subdirectory(external/JUCE)

juce_add_plugin(DrumBlend
    COMPANY_NAME              "ClientCompany"          # TBD
    PRODUCT_NAME              "DrumBlend"              # TBD
    BUNDLE_ID                 "com.clientcompany.drumblend"   # TBD, frozen after first release
    PLUGIN_MANUFACTURER_CODE  Ccmp                     # TBD: 4 chars, ≥1 uppercase; frozen
    PLUGIN_CODE               Dbld                     # TBD: 4 chars, first uppercase rest lowercase; frozen
    FORMATS                   AU VST3 Standalone
    IS_SYNTH                  TRUE
    NEEDS_MIDI_INPUT          TRUE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES           Instrument Drum
    AU_MAIN_TYPE              kAudioUnitType_MusicDevice
    HARDENED_RUNTIME_ENABLED  TRUE
    COPY_PLUGIN_AFTER_BUILD   TRUE)

target_compile_definitions(DrumBlend PUBLIC
    JUCE_WEB_BROWSER=0  JUCE_USE_CURL=0  JUCE_VST3_CAN_REPLACE_VST2=0)
```

- **BLD-01** Version number from the git tag; shown in About and stored in state.
- **BLD-02** Warnings as errors for project code (not for JUCE).
- **BLD-03** `clang-format` file in repo; CI checks formatting.

### 16.3 Allowed dependencies

JUCE (incl. bundled VST3 SDK), Catch2 (tests), pluginval (CI tool), Inno Setup (Windows installer). Nothing else without approval. JSON via `juce::JSON`; FFT via `juce::dsp::FFT`.

**Licensing to confirm before release:** the client/studio needs a JUCE 9 commercial licence tier that matches their revenue (AGPLv3 is not viable for a closed-source product). The VST3 SDK is MIT-licensed since SDK 3.8; check the separate guidelines for using the VST logo.

### 16.4 CI (GitHub Actions)

Matrix: `windows-latest` and `macos-latest`. Steps: checkout with submodules → configure → build Release → unit tests → pluginval (`--strictness-level 10 --validate <plugin>`, GUI tests skipped on headless runners) → **auval** on macOS (`auval -v aumu Dbld Ccmp`) → (on tags) sign, notarise, build installers, upload artefacts. Separate macOS job with RealtimeSanitizer (RT-07).

### 16.5 Signing & notarisation

- macOS: Developer ID Application certificate for the bundles, Developer ID Installer for the `.pkg`; hardened runtime; `xcrun notarytool submit … --wait` then `xcrun stapler staple`. Secrets come from CI secrets — never committed.
- Windows: Authenticode signing of the installer and the VST3 binary (OV/EV certificate or Azure Trusted Signing) to avoid SmartScreen warnings.

### 16.6 Installers

| | Windows (Inno Setup) | macOS (pkg) |
|---|---|---|
| VST3 | `C:\Program Files\Common Files\VST3\DrumBlend.vst3` | `/Library/Audio/Plug-Ins/VST3/DrumBlend.vst3` |
| AU | — | `/Library/Audio/Plug-Ins/Components/DrumBlend.component` |
| Standalone (optional) | `C:\Program Files\<Company>\DrumBlend\` | `/Applications/DrumBlend.app` |
| Starter kits (no audio) | inside the plugin binary (BinaryData) | inside the plugin binary (BinaryData) |
| Sample content | none: users import their own (§6.5) | none |

- **INS-01** The installer ships no sample content. The libraries folder and settings are created on first run (not by the installer), so they land in the right user's account.
- **INS-02** Uninstaller removes binaries; never touches user libraries, imported audio, presets or source recordings.

---

## 17. Host compatibility: Logic Pro & FL Studio

### 17.1 Logic Pro (AU)

- **HOST-L01** Must pass `auval` — Logic refuses plugins that fail validation. Test after every build on macOS; reset Logic's AU cache via its Plug-in Manager (or `killall -9 AudioComponentRegistrar`) when codes or bus layouts change.
- **HOST-L02** Multi-output: declare Main + 15 aux stereo buses so Logic offers **"Multi Output (16x Stereo)"** besides the plain Stereo variant. `isBusesLayoutSupported` accepts: main mono or stereo; each aux disabled or stereo.
- **HOST-L03** Logic only calls `processBlock` for an instrument when the track is playing, selected or record-armed ("live" mode). GUI audition on a non-selected track may stay silent — expected; document it in the manual.
- **HOST-L04** Logic may switch between small (live) and large (playback/bounce) block sizes and processes offline bounces faster than realtime → RT-06, ST-09.
- **HOST-L05** Logic Drummer and Drum Machine Designer output GM-style notes; the GM map (Appendix B) must play the GM starter kit (filled with the user's sounds) correctly with Logic Drummer.
- **HOST-L06** Parameter groups (PAR-04) appear in Logic's automation menu; verify names and ranges show correctly, including dB units.
- **HOST-L07** Apple Silicon: native arm64 in-process; Intel Macs: x86_64 slice. Rosetta hosting must also work.

### 17.2 FL Studio (VST3, Windows + macOS; AU on macOS also works)

- **HOST-F01** FL may deliver variable buffer sizes, including very small ones, unless "Use fixed size buffers" is enabled → P-3 and RT-06.
- **HOST-F02** FL calls `getStateInformation` frequently (e.g. for its own undo) → ST-02.
- **HOST-F03** Multi-out: aux outputs appear in the wrapper's "Processing" panel and can be routed to mixer inserts; verify each aux and the Main fallback (MXR-11).
- **HOST-F04** FL piano-roll default note velocity is ≈ 100/127 (78 %): with default zones, this must land in a musically sensible layer (one of the upper-middle layers, not the hardest).
- **HOST-F05** "Smart disable" may stop calling `processBlock` when the plugin is silent; voices must resume correctly and never play stale audio.
- **HOST-F06** Note names: FL labels MIDI 60 as C5 → the note-name convention setting (§13.4) must make pad labels match what the FL user sees.
- **HOST-F07** Windows display scaling 100/125/150/200 % and FL's plugin window scaling: editor stays sharp, hit-areas correct, no clipped text.
- **HOST-F08** Multiple instances (10+) in one project share the library index and sample cache (LIB-10/11).

### 17.3 Host test checklist (per host, recorded in `docs/HOST_TESTS.md`)

1. Scan/validate, instantiate, open/close editor 20×.
2. Play MIDI from piano roll and from a controller; velocity layers switch at the expected values.
3. Mic blend: 100 % each mic, 50/50 pairs, Smart law level check by ear and meter.
4. Automate a mic weight, pad level and mic VCA; read back exactly.
5. Save project, quit, reopen: everything restored (incl. layer overrides, alignment, routing, editor size).
6. Offline bounce/export immediately after opening the project (ST-09): no missing hits; bounce = realtime playback (within quality-setting differences).
7. Multi-out routing to separate tracks; disable aux → Main fallback.
8. Change sample rate (44.1 ↔ 48 ↔ 96) and buffer size during playback.
9. Move a project between Windows and macOS (FL): sounds resolve via library ID.
10. Missing library → relink flow.
11. 10 instances: RAM sharing visible, CPU acceptable.
12. Transport start twice → identical render (RR determinism).
13. Run the Import Wizard inside the host while the transport plays: no dropouts, host UI stays responsive, cancel works.
14. Load a kit over the memory budget, and one with a library file deleted or truncated: warnings shown, fallbacks audible, no crash.
15. Import in instance A while instance B (same DAW) is open: B's browser updates and its missing pads resolve (LIB-19).

---

## 18. Testing & acceptance

### 18.1 Unit tests (Catch2)

Velocity curve & zone mapping (edges 1, 127, boundaries, disabled layers, lock) · RR sequences (cycle, random-no-repeat, determinism, reset) · blend normalisation (MIX-03/05), blend laws, Smart `g(w)` against hand-computed values · blend-pad geometry (corners, edge midpoints, centre) · alignment offset math (fractional, negative) · choke/steal logic · solo/mute matrix truth table · state round-trip and migrations · manifest parsing incl. malformed JSON · import token parsing, mic aliases, stereo pairing, layer clustering · memory estimates.

### 18.2 DSP / phase tests (render-based, using a synthetic fixture library)

| ID | Test | Pass criterion |
|---|---|---|
| T-NULL-1 | Single mic 100 % (Free, 0 dB, trim 0 dB, tune 0, host SR = library SR, As recorded, no envelope, pan law 0 dB, centre), note at v=127 | Each output channel equals the source file, **bit-exact** |
| T-NULL-2 | Same conditions, Linked + Linear law, 50/50 of mics A and B | Equals 0.5·A + 0.5·B within −120 dBFS |
| T-POL-1 | Same conditions, two identical mic files, one polarity-inverted, 50/50 Linear | Output ≤ −120 dBFS |
| T-ALIGN-1 | Fixture with **band-limited** pulses (cutoff 0.4·fs) centred at 0, 12.5 and 30 samples in three mic files; Library aligned mode; Sinc quality | Summed peak at one sample position; peak level ≥ 2.85 × single-pulse peak |
| T-ALIGN-2 | Same fixture at host 44.1 kHz with 48 kHz library, and with tune +3 st | Relative mic lags preserved within 0.02 source samples (xcorr) |
| T-BLOCK-1 | Same MIDI rendered at block sizes {1, 7, 32, 64, 128, 441, 512, 1024, 4096} and random variable 1–2048 | All outputs bit-identical |
| T-MIDI-1 | Note-on at offset *k* in block | First non-zero output sample at *k* + file pre-roll |
| T-RR-1 | Same sequence rendered twice after transport start | Bit-identical |
| T-CLICK-1 | Choke, steal, mute, solo during playback | No sample-to-sample jump > threshold derived from the fade slope |
| T-SMART-1 | All 2- and 3-mic blends in 10 % steps on real-ish fixture | K-weighted RMS within ±1 dB of single-mic reference |
| T-MULTI-1 | Pad routed to Aux 3; then Aux 3 disabled | Signal only on Aux 3; then on Main |
| T-SR-1 | 44.1/48/88.2/96/192 kHz | Onset error < 0.1 sample; no aliasing above −90 dBFS for pitch +12 st (High quality) |
| T-RT-1 | Render path under RTSan + allocation hook | Zero violations |
| T-IMP-1 | Map step on fixture names incl. aliases, L/R pairs, folders, unmatched files | Exact expected mapping; unmatched files reported (QA-16) |
| T-IMP-2 | Loudness clustering on synthetic hits at known levels | Correct layer count, assignment and order |
| T-IMP-3 | Fixture where mic files were cut individually with known random offsets | After Re-sync, every hit's corrected lag equals the median within 0.1 sample (DECISIONS D-0012); T-ALIGN-1 passes on the result |
| T-IMP-4 | Consolidation 96 kHz → 48 kHz | Relative mic lags preserved within 0.02 samples; onsets within 0.1 sample |
| T-IMP-5 | Import the same sources twice with the same profile | Byte-identical manifests |
| T-IMP-6 | One broken fixture per QA check | Exactly that check fires, with the expected level and fix |
| T-IMP-7 | Incremental re-import after adding/changing files | Only affected sounds re-analysed; user overrides preserved |
| T-IMP-8 | Kill the process during Write | Previous library intact, no partial files visible |
| T-IMP-9 | Fuzzed/corrupt audio files (truncated headers, wrong chunk sizes, absurd channel counts or lengths) | QA-14 reported; no crash, no hang, no huge allocation (run under ASan/UBSan) |
| T-IMP-10 | Auto-detect on a corpus of ≥ 10 real-world naming schemes | Correct proposal for ≥ 8; the others fall back to the manual Map step with a preview |
| T-LIB-1 | Save a project, remove the library, re-import the same recordings (new `libraryId`), reopen | All pads resolve via name/fingerprint (LIB-18) and render identically |
| T-LIB-2 | Two instances import into the same library at once | Second is refused with a clear message; library intact |
| T-MEM-1 | Fail the Nth loader allocation (injection) | No crash; pad partially loaded; MEM-09 fallbacks audible; audio thread unaffected |
| T-MEM-2 | Estimate vs. actual allocation, all storage formats | Within 1 % |
| T-MEM-3 | Missing RR / layer / mic | Behaviour exactly per MEM-09 |
| T-MEM-4 | Int24 and Int16 storage | Int24 bit-exact vs. Float32 for 24-bit sources; Int16 error ≤ −90 dBFS |
| T-MEM-5 | Kit switch | Peak memory ≤ estimate; no voice reads freed memory |
| T-MEM-6 | Changed, truncated and deleted files after import | Flagged per MEM-14; no crash |

### 18.3 Validation tools

pluginval strictness 10 (both platforms, both formats), auval (AU), Steinberg VST3 validator (optional, from SDK).

### 18.4 Acceptance (v1.0 release gate)

All Must items in §5 implemented; all tests in §18 green in CI; host checklist §17.3 signed off for Logic (Apple Silicon + Intel), FL Win, FL Mac; performance targets §15.2 met; installers signed and notarised; no open crash bugs; DECISIONS.md complete.

---

## 19. Milestones

Each milestone ends with: CI green on both platforms, a short demo, and the DoD checklist. Stop for review after each.

| # | Milestone | Content | Definition of Done |
|---|---|---|---|
| M0 | Skeleton | Repo, CMake, JUCE submodule, empty synth plugin (VST3/AU/Standalone), CI matrix, pluginval + auval in CI, clang-format | Loads in Logic and FL (silent), CI green |
| M1 | Library model & import core | Manifest schemas, `LibraryIndex`, import core (token parsing, mic and layer configuration model, all QA checks + fixes, analysis, consolidation, profiles, report), CLI, fixture generator incl. deliberately broken fixtures | T-IMP-1…8 green; 2–3 real client sounds import with a clean report |
| M2 | Core engine | Voice pool, sample-locked multi-mic playback, RAM `SampleSource`, interpolators, velocity mapping, RR, envelope, choke/steal, sample-accurate MIDI, 16 pads, core parameters, minimal debug UI | T-NULL-1, T-BLOCK-1, T-MIDI-1, T-RR-1, T-CLICK-1, T-RT-1 green |
| M3 | Blend & phase | Linked/Free blend, laws incl. Smart, layer overrides, alignment modes, polarity, auto-align, onset normalisation | T-NULL-2, T-POL-1, T-ALIGN-1/2, T-SMART-1 green |
| M4 | Mixer engine | Pad channels (pan/width/mono-stereo), mic VCAs, solo/mute matrix, master, metering, multi-out + fallback | T-MULTI-1 green; Logic multi-output and FL multi-out verified |
| M5 | GUI | Design system/LookAndFeel, header, Kit view, Velocity × Mic map, Mic Blend panel + blend pad, Mixer view, Align view, Browser, Settings, resizing/scaling | Clickable end-to-end; GUI-xx reviewed against wireframes; editor perf targets met |
| M5b | Import Wizard & library management | All wizard steps (GUI-50…60) incl. first-run flow and auto-detect, library manager (§6.13), portable references (LIB-18), live updates (LIB-19), in plugin and Standalone | Hallway test: 3 people who never saw the plugin import a recording session and play it within 10 minutes; result identical to the CLI with the same profile; T-IMP-9/10, T-LIB-1/2 green |
| M6 | State & workflow | Full state save/restore, migrations, presets (kit/mix/blend), undo/redo, MIDI learn, note-name convention, missing-library relink | T-STATE/T-MIG green; host checklist items 5, 9, 10 pass |
| M7 | Memory & edge cases | Storage formats, estimates + budget, over-budget policies, MEM-09 fallbacks, allocation-failure handling, prefault, changed/missing files, purge, shared-cache accounting | T-MEM-1…6 green; 10-instance and over-budget host tests (§17.3 items 11, 14) pass |
| M8 | Hardening & release | Full host matrix, performance tuning, installers, signing, notarisation, manual/quick-start | §18.4 release gate passed |

---

## 20. Open questions for the client (with working defaults)

The agent builds with the **working default** until the client answers. Everything here is configurable via the manifest or a constant, so answers don't require redesign.

| # | Question | Working default |
|---|---|---|
| Q1 | Which mics exactly, and is the mic set the same for every sound? | **Decided:** configured at import (§6.6), 1–8 mics, per-sound subsets allowed |
| Q2 | Mono or stereo per mic? | **Decided:** configured per mic at import, incl. L/R file pairs → stereo |
| Q3 | How many velocity layers and round robins per sound? | **Decided:** configured at import (§6.7): 1–32 layers, 1–16 RR, from token, folder or loudness clustering |
| Q4 | Sample rate and bit depth? | **Decided:** anything IMP-07 supports; converted only when consolidating (§6.10) |
| Q5 | Were the mic files of each hit cut together? Normalised per file? | **Decided:** nothing is assumed; validated and repaired at import (§6.8). 2–3 real sounds early are still useful to tune thresholds |
| Q6 | Total library size, and typical size per kit? | **Decided:** fits in RAM; RAM-resident engine with edge-case handling (§7.7), no disk streaming in v1 |
| Q7 | Current file naming? | Any naming; parsed by the import token pattern or regex (GUI-51) |
| Q8 | Pad sampler (any sound on any pad) or fixed kits? | **Decided:** pad sampler, 16 pads, starter kits without audio |
| Q9 | Time-aligned or as-recorded as default? | Library aligned (the user can curate per sound in Review/Align) |
| Q10 | Plugin licence activation / copy protection? | None in v1 (architecture leaves room). Sample protection is not applicable: users import their own recordings |
| Q11 | Product name, company name, brand colours, logo, 4-char manufacturer code | Placeholders (§16.2) |
| Q12 | Built-in FX (EQ, compression, reverb)? | Not in v1 |
| Q13 | Multi-output needed? | Yes, 16 stereo |
| Q14 | Minimum OS versions? | Windows 10 x64, macOS 11 |
| Q15 | Ship the Standalone app? | Built, not shipped |
| Q16 | Library distribution? | **Decided:** none; no sample content is shipped |
| Q17 | Hi-hat articulations via CC4? | Not in v1 |
| Q18 | Pro Tools (AAX) later? | Not planned; architecture doesn't block it |
| Q19 | UI language(s)? | English (strings centralised) |
| Q20 | JUCE licence tier held by the studio/client? | Must be confirmed before release |
| Q21 | Who imports? | **Decided:** every user, into their own local install, via the Import Wizard in the plugin. The CLI is an optional power-user tool |

---

## Appendix A — Parameter table

Per pad (`NN` = 01…16) — 18 parameters × 16 pads = 288:

| ID | Name | Range | Default | Unit / taper |
|---|---|---|---|---|
| `padNN_level` | Pad NN Level | −∞ … +12 | 0 | dB, fader taper (MXR-15) |
| `padNN_pan` | Pad NN Pan | −100 … +100 | 0 | — |
| `padNN_width` | Pad NN Width | 0 … 200 | 100 | % |
| `padNN_tune` | Pad NN Tune | −24 … +24 | 0 | semitones (integer steps) |
| `padNN_fine` | Pad NN Fine | −100 … +100 | 0 | cents |
| `padNN_start` | Pad NN Start | 0 … 50 | 0 | ms |
| `padNN_attack` | Pad NN Attack | 0 … 200 | 0 | ms, skewed |
| `padNN_decay` | Pad NN Decay | 10 ms … 20 s, Off | Off | s, log |
| `padNN_mute` | Pad NN Mute | bool | off | — |
| `padNN_solo` | Pad NN Solo | bool | off | — |
| `padNN_mic1` … `padNN_mic8` | Pad NN Mic n | 0 … 1 | from `defaultWeight` | raw weight (Linked: normalised in DSP; Free: mapped to −∞…+6 dB) |

Mics (`n` = 1…8) — 3 × 8 = 24:

| ID | Name | Range | Default |
|---|---|---|---|
| `micN_level` | Mic n Level (VCA) | −∞ … +12 dB | 0 dB |
| `micN_mute` | Mic n Mute | bool | off |
| `micN_solo` | Mic n Solo | bool | off |

Master — 1: `master_level` (−∞ … +6 dB, default 0).

**Total: 313 automatable parameters** (16 × 18 + 8 × 3 + 1). Hold and Release live in kit state (not automatable) unless the client asks otherwise.

---

## Appendix B — Default MIDI maps

**Chromatic 16-pad map** (empty kit and "Chromatic 16" starter kit; matches Logic Drum Machine Designer): pads 1–16 = MIDI 36–51.

**GM drum map** ("GM Kit" starter kit; compatible with Logic Drummer and most MIDI drum loops):

| Pad | Sound role | MIDI note | Logic name (C3 = 60) | FL name (C5 = 60) |
|---|---|---|---|---|
| 1 | Kick | 36 | C1 | C3 |
| 2 | Snare | 38 (+40 alt) | D1 | D3 |
| 3 | Side stick / rim | 37 | C#1 | C#3 |
| 4 | Clap | 39 | D#1 | D#3 |
| 5 | Hi-hat closed | 42 | F#1 | F#3 |
| 6 | Hi-hat pedal | 44 | G#1 | G#3 |
| 7 | Hi-hat open | 46 | A#1 | A#3 |
| 8 | Tom low (floor) | 41 (+43) | F1 | F3 |
| 9 | Tom mid | 45 (+47) | A1 | A3 |
| 10 | Tom high | 48 (+50) | C2 | C4 |
| 11 | Crash 1 | 49 | C#2 | C#4 |
| 12 | Ride | 51 | D#2 | D#4 |
| 13 | Ride bell | 53 | F2 | F4 |
| 14 | Crash 2 | 57 | A2 | A4 |
| 15 | China | 52 | E2 | E4 |
| 16 | Splash | 55 | G2 | G4 |

Hi-hat pads 5/6/7 share choke group 1 by default.

---

## Appendix C — Phase quick reference

| Situation | Effect | What the product does |
|---|---|---|
| Two mics, equal level, time offset Δt | Notches at (2k+1)/(2Δt); 1 ms → 500 Hz, 1.5 kHz… | Library-aligned offsets (PH-08), Align view, auto-align |
| Polarity flip (e.g. ribbon rear lobe, bottom mic) | Strong low-end cancellation | Calibration polarity, Ø per mic, correlation readout < 0 flagged |
| Files trimmed individually | Random lags per hit → inconsistent tone per hit | QA-01/02 at import + Re-sync fix; QA-11 warns when time of arrival is lost |
| Per-file normalisation | Mic ratios change per layer → blend sounds different per velocity | QA-04 at import; per-layer gain restore; trims per sound |
| Different SRC per mic | Different group delay per mic | Shared interpolator (PH-03); group-identical, delay-compensated SRC at consolidation (IMP-11) |
| Latency on some channels only | Mic offset changes | Zero-latency rule (PH-06) |
| Layer crossfade | Two different takes summed → flam/comb | Off by default, onset normalisation forced (VEL-14) |
| DC removal by high-pass on one mic | Phase shift at low frequencies on that mic only | Mean subtraction only (QA-07) |
| Blending correlated vs uncorrelated mics | Level jumps up to ±3 dB | Smart blend (§9.4) |

Speed of sound ≈ 343 m/s → 1 ms ≈ 34.3 cm; at 48 kHz, 1 sample ≈ 7.1 mm.

---

## Appendix D — Templates

### docs/DECISIONS.md entry

```markdown
## D-0007 — Offline render waits for pending sample loads
- Date: 2026-12-xx
- Context: Hosts may bounce immediately after loading a project; async loading would drop hits.
- Decision: In isNonRealtime() mode, processBlock waits (max 30 s) for the loader.
- Alternatives: block in setStateInformation (stalls host UI); render silence (wrong output).
- Spec refs: ST-09, RT-02
```

### Milestone report

```markdown
## Milestone Mx report
- Implemented: (IDs)
- Tests: (passed / failed / added)
- pluginval / auval: (result)
- Deviations from spec: (with DECISIONS.md refs)
- Open issues / risks:
- Next: (Mx+1 scope confirmation)
```
