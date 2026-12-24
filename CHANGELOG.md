# Changelog

All notable changes to DrumBlend are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to
[Semantic Versioning 2.0.0](https://semver.org/spec/v2.0.0.html):

- **`v0.x.y`** — Pre-1.0 development and studio-test builds prior to the `v1.0.0` release gate (`SPEC.md` §18.4: final branding, JUCE commercial licence confirmation, signed installers, and manual Logic/FL sign-off).
- **`MAJOR` (`X.0.0`)** — Incompatible breaking changes (note: automatable parameter IDs and ordering remain frozen per `SPEC.md` P-6).
- **`MINOR` (`X.Y.0`)** — Backwards-compatible features, UI milestones, or additive state/manifest schema migrations.
- **`PATCH` (`X.Y.Z`)** — Backwards-compatible bug fixes, DSP tuning, layout polish, and packaging/CI fixes.
- **Pre-releases (`vX.Y.Z-studio.N`, `vX.Y.Z-rc.N`)** — Tagged for studio testing or release candidates; published automatically as GitHub Pre-releases.

Version strings are derived automatically from git tags (`vMAJOR.MINOR.PATCH[...]`) via `cmake/GitVersion.cmake` (`SPEC.md` BLD-01), shown in the Status Bar and **Settings → About**, embedded in presets, project state, and library manifests, and packaged into Windows/macOS installers on tagged releases.

---

## [Unreleased]

### Fixed

- Sounds that are no longer used are freed from RAM. Changing kits, purging a mic or choosing a compact format now lowers memory use.
- Opening a project that is over the memory budget while the plug-in window is open no longer loses the kit when the dialog is cancelled or closed.
- Purging a mic or changing the storage format no longer silences the pads while they reload.
- Undo no longer shows the over-budget dialog when there is nothing to load.

---

## [0.2.0-studio.2] - 2026-12-13

Signed & notarised Universal macOS + Windows studio-test release.

### Fixed
- **Windows Inno Setup CI packaging:** pass absolute `BuildDir`, `RepoRoot`, and `OutputDir` paths to `iscc` so relative path resolution from `packaging/windows/` finds `THIRD_PARTY_NOTICES.md`, `CHANGELOG.md`, `docs/MANUAL.md`, and `build/`.
- **macOS signing & notarisation CI hardening:** strip stray whitespace when decoding base64 `.p12`/`.p8` secrets, explicitly select the temporary CI keychain via `--keychain`, and grant `codesign`/`productsign` partition access.

---

## [0.2.0-studio.1] - 2026-12-12

Studio-test build consolidating the 2027 native JUCE 9 UI overhaul, M7 memory management, full Import Wizard & post-import mic editing, and M8 installers.

### Added
- **2027 Studio Obsidian & Luminous Amber UI (`D-0061`):**
  - Embedded static **Inter 4.1** (UI) and **JetBrains Mono** (tabular numeric readouts) fonts via `drumblend_assets` (SIL OFL 1.1).
  - Layered obsidian card/well elevation hierarchy, 1 px specular top highlights, GPU-friendly radial glow gradients, and custom vector DrumBlend brand mark.
  - Machined rotary encoders with glowing value arcs, sculpted studio faders with calibrated unity ticks, gradient pill sliders, and emerald/amber/coral precision meters.
  - Velocity-reactive 16-pad grid with mono MIDI note badges, top light-pipes, and per-pad mini mic-blend stacked bars.
  - Radial barycentric colour field, concentric rings, mic filaments, and glowing puck in the Blend Pad.
  - Obsidian oscilloscope wells with vertical ms grid, glowing `0 ms` onset cursor, translucent waveform fills, and colour-coded correlation pills in Align view.
  - Connected pill-node step progress bar with completion checkmarks in the Import Wizard.
- **Version visibility & SemVer release automation:**
  - Status Bar right-aligned mono version badge (`vX.Y.Z`) and offline one-time *"Updated to DrumBlend X.Y.Z"* notice via `settings.json` (`lastSeenVersion`).
  - Automated GitHub Releases on `v*` tags attaching Windows `.exe`, macOS Universal `.pkg`, `SHA256SUMS.txt`, and changelog notes.
- **M7 Memory Management (`D-0059`):** Float32 / packed Int24 / TPDF-dithered Int16 RAM storage (`MEM-02`), exact pre-load estimates, process-wide shared sample cache (`MemoryManager`), over-budget non-modal dialog & headless policies, allocation-failure & `MEM-09` playback fallbacks, page prefaulting, changed/corrupt file flags, manual Mic VCA Purge (`MXR-06`), and trigger-prioritised kit loading (`T-MEM-1..6`).
- **M5b Import Wizard & Post-Import Mic Editing (`D-0058`):** Explicit regex toggle in Map, mono/stereo badges + drag-drop token aliasing/stereo pairing + existing-library mic mapping in Mics, interactive loudness scatter plot + folder source + templates + merge/split/rename/exclude/move in Layers, grouped Validate view with expandable technical details, Sound × Mic matrix + per-hit take corrections in Review, and inline *Edit mics…* (`MIC-10`) in Settings.
- **M8 Packaging & Documentation (`D-0060`):** Windows Inno Setup 6 installer (`packaging/windows/DrumBlend.iss`), macOS Universal `.pkg` builder with signing/notarisation hooks (`packaging/macos/build_pkg.sh`), user manual (`docs/MANUAL.md`), and `THIRD_PARTY_NOTICES.md`.

### Changed
- Sinc interpolation tables tuned to Kaiser β = 9.0 with steeper pitched-up cutoffs (`D-0057`), keeping +12 st High-quality stopband aliasing below −90 dBFS (`T-SR-1`).
- Regenerated all 16 UI screenshots in `docs/screenshots/`.

### Fixed
- macOS arm64 strict clang fixes (`<cstddef>`, `-Wshadow-uncaptured-local`, `-Wcast-align` byte-buffer casts).
- Eliminated a wakeup race in `KitManager::waitUntilLoaded()` by replacing `WaitableEvent` with a mutex + `condition_variable`.
- Header stats strip wrapping at `1000 × 640`, playback knob label truncation at `1280 × 800`, and Layers scatter plot y-axis spacing.

---

## [0.1.0] - 2026-12-10

Initial milestone baseline covering M0 through M6.

### Added
- **M0 Skeleton:** JUCE 9.0.6 VST3 / AU / Standalone plugin, 313 frozen automatable parameters, 16 stereo output buses, GitHub Actions CI (`clang-format`, `ctest`, `pluginval`, `auval`, macOS RTSan).
- **M1 Import Core & CLI:** Library/sound manifest schema, naming auto-detection, mic & layer configuration, 18 QA checks + phase-safe fixes, calibration, transactional writer, and `drumblend-import` CLI (`T-IMP-1..10`).
- **M2–M4 Audio Engine & Mixer:** Sample-locked multi-mic playback, Direct/Hermite/sinc interpolation, velocity curves & zones, round robins, envelopes, choke groups, Linked/Free blend with Smart covariance loudness compensation, alignment modes & auto-align, pad strips, mic VCAs, mute/solo matrix, 16 stereo outputs with Main fallback, and peak/RMS/correlation/LUFS metering.
- **M5–M6 GUI, State & Workflow:** Full editor views (Kit, Mixer, Align, Browser, Settings, 8-step Import Wizard), full state save/restore with schema migrations, kit/mix/blend presets & starter kits, 100-step undo/redo, MIDI CC & note learn, portable library references, live cross-instance registry updates, and missing-library relink.
