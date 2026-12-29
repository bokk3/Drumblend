# DrumBlend Roadmap & Task List

Living engineering & product roadmap for **DrumBlend** (`v0.2.0-studio.2` -> `v0.3.0-studio` -> `v1.0.0` & multi-studio white-label licensing).

Consolidates:
- Visual & UX audit findings across all 16 UI views (`docs/screenshots/`)
- Remaining engine, memory, and real-time findings from `AUDIT.md`
- White-label licensing & signing milestones (`docs/WHITE_LABEL.md`)
- Release gates from `SPEC.md` §18.4 and `docs/HOST_TESTS.md`

---

## Phase 1 — Visual & UX Polish (UI Audit)

### Batch 1 — High-priority visual fixes (`completed on feat/roadmap-and-ui-batch-1`)
- [x] **UI-1 — Header Master Meter labelling** (`source/gui/Header.cpp`): add an explicit `OUT` caption next to the header master meter so it is never mistaken for a RAM usage bar under `RAM 6 MB/7.9 GB`.
- [x] **UI-2 — Mixer console alignment & polish** (`source/gui/MixerView.cpp`): align `Pan`, `Ø M S`, and `0.0 dB` faders across all 16 pad strips using a shared `maxRackHeight` when `Mics` is enabled; fix `"mics"` -> `"Mics"` capitalization.
- [x] **UI-3 — Bipolar sliders in Wizard Step 7** (`source/gui/WizardPages.cpp`, `source/gui/Controls.cpp`): set `spec.bipolar = true` on `Trim`, `Offset`, `Hit offset`, `Hit gain`, and `DC` so `0` renders from the centre instead of a 50% filled bar from the left, with a subtle centre zero-tick.
- [x] **UI-4 — Import Wizard modal coverage** (`source/gui/ImportWizard.cpp`): eliminate the half-sliced status bar bleeding underneath the bottom 12 px of the Import Wizard overlay.
- [x] **UI-5 — Contrast on bright amber bars & `Conf` pills** (`source/gui/Controls.cpp`): deepen horizontal bar fill with a luminous top rim so white labels & tabular readouts stay high-contrast across amber/cyan/pink fills.

### Batch 2 — Medium-priority usability & minimum-size polish (`completed on feat/roadmap-and-ui-batch-1`)
- [x] **UI-6 — Minimum window size (`1000×640`) truncation fixes** (`source/gui/KitView.cpp`, `source/gui/VelocityMap.cpp`): shorten `"Choke ms"` -> `"Choke"` when narrow so it never collides with `"Release"`; tighten `VelocityMap` header hint below 260 px and centre-clamp the live velocity value badge on the needle.
- [x] **UI-7 — `Decay = Off` ring & `VelocityMap` hit-flash** (`source/gui/Controls.cpp`, `source/gui/VelocityMap.cpp`): suppress the luminous value arc when a knob reads `"Off"`; paint the velocity hit-flash behind the mic bar with a crisp outer border glow so stacked mic colours stay vibrant.
- [x] **UI-8 — Wizard Step 3 column headers & Step 8 primary CTA** (`source/gui/WizardPages.h`, `source/gui/WizardPages.cpp`): add column headers (`ID`, `Name`, `Short`, `Role`, `Default blend`, `Ref`) on `MicsPage`, and style `Start` on `WritePage` with the primary luminous amber accent.
- [x] **UI-9 — Align View controls & vertical space** (`source/gui/AlignView.cpp`): clarify top controls (`Take N`, `Ref: <mic>`), show active toggle state on `A: aligned` / `B: as recorded`, and raise waveform row height cap (`110` -> `156`) to use vertical space below `SUM`.
- [x] **UI-10 — Secondary view polish** (`WizardPages.h`, `WizardPages.cpp`, `SettingsPanel.cpp`, `BrowserView.cpp`):
  - Step 4 (`Layers`): `dB` Y-axis units, conditional `"drag dashed lines"` hint only in loudness mode, wider `"Order by loudness"` button, wider `"Dynamics words"` editor scrolled to start.
  - Step 5 (`Validate`): emerald empty-state confirmation card when 0 problems found; disable `"Apply recommended fixes"` when nothing needs fixing.
  - Settings: coral destructive text tint on `Remove...`, extra breathing room below `"(applies when the host restarts audio)"`.
  - Browser: muted empty-state placeholder text in the preview waveform well before Play.
- [ ] **UI-11 — Regenerate clean screenshots** (`docs/screenshots/`): run `DrumBlendTests "[.screenshots]"` after merging Phase 1 so committed screenshots reflect all UI-1..UI-10 fixes and avoid local username paths.

---

## Phase 2 — Engine, Memory & Real-Time Audit Closure (`AUDIT.md`)

*(Findings #1, #2, #3, and #8 from `AUDIT.md` are already fixed on `main` in PR #1 / `304525e`.)*

- [x] **AUD-4 (Medium) — Preserve ringing voice gains on sound swap / clear (`ENG-31`)**: freeze a ringing voice's mic gains in `Voice::freezeGains` / `DrumEngine::renderRange` when its `SoundData` no longer matches the pad's current snapshot; added Catch2 regression test in `tests/EngineTests.cpp`.
- [x] **AUD-5 (Medium) — Enforce memory budget on `Auto-fill`**: track per-pad `reservedBytes` for queued background loads in `KitManager`, add batch `KitManager::assignSounds` with a single combined budget check & prompt for `presets::autoFill`; added Catch2 test in `tests/MemoryTests.cpp`.
- [x] **AUD-6 (Medium) — Real-time safety hardening & Sanitizers in CI (`RT-01`, `T-IMP-9`)**: skip MIDI events with `numBytes > 3` before `MidiMessageMetadata::getMessage()` in `PluginProcessor::handleControllers` and `DrumEngine::process` (preventing SysEx `malloc` on the audio thread), added SysEx zero-allocation test, and added a macOS `ASan + UBSan` CI job in `.github/workflows/build.yml`. *(Note: upstream LLVM RealtimeSanitizer `RTSan` can be layered on once AppleClang ships `libclang_rt.rtsan` or via Homebrew LLVM.)*
- [x] **AUD-7 (Low) — Non-blocking session restore / undo (`D-0047`)**: cache parsed `SoundDefinition` manifests in `KitManager::soundDefinitions` (populated on load and cleared on `refreshLibraries`) and forbid synchronous disk reads during undo/redo (`isNewKit == false`).
- [x] **AUD-9 (Low) — Loader thread pool sizing (`SPEC §7.1`)**: size `KitManager::loader` to `std::clamp(juce::SystemStats::getNumCpus() - 1, 2, 8)` instead of hardcoded `2`.
- [ ] **AUD-IMP — Second-pass code audit**: audit areas not covered in `AUDIT.md` (import core, Import Wizard, installers).

---

## Phase 3 — White-Label Multi-Studio Licensing & Code Signing

- [x] **WL-1 — Parameterise brand identity across CMake & installers** (`9a7812f`, `dd4238a`): `DB_COMPANY_NAME`, `DB_PRODUCT_NAME`, `DB_BUNDLE_ID`, `DB_MANUFACTURER_CODE`, `DB_PLUGIN_CODE`, and Windows `WIN_APP_ID`.
- [x] **WL-2 — Per-studio signed release workflow** (`9a7812f`): `.github/workflows/studio-release.yml` + `docs/WHITE_LABEL.md` using GitHub Environments and private downloadable delivery bundles.
- [x] **WL-3a — Dual Windows signing & cryptographic verification pipeline** (`packaging/windows/sign_windows.ps1`, `packaging/macos/build_pkg.sh`, `.github/workflows/build.yml`, `.github/workflows/studio-release.yml`): supports both **Azure Trusted Signing** and **PFX `signtool`** with automatic `signtool verify /pa`, `codesign --verify --deep --strict`, `pkgutil --check-signature`, and `xcrun stapler validate`.
- [x] **WL-4a — Studio onboarding CLI & co-installation collision checker** (`packaging/onboard_studio.py`): zero-dependency CLI to validate studio IDs (also wired into `studio-release.yml` pre-flight), generate unique `WIN_APP_ID` GUIDs, provision GitHub Environments via `gh`, and verify zero ID/path collisions across multiple studio profiles.
- [ ] **WL-3b (Manual/Account) — Provision Windows signing credentials**: add Azure Trusted Signing secrets (`AZURE_TRUSTED_SIGNING_*`) or PFX secrets (`WIN_CERT_PFX_*`) in GitHub Settings -> Secrets and flip `require_windows_signing` default to `true`.
- [ ] **WL-4b (Manual/DAW) — Live multi-studio co-installation test**: provision two test studio environments with `onboard_studio.py`, run `studio-release`, and verify both branded plug-ins coexist cleanly in Logic Pro & FL Studio.

---

## Phase 4 — Release Gate (`v0.3.0-studio` -> `v1.0.0`)

- [ ] **REL-1 — Cut `v0.3.0-studio.1` pre-release**: ship PR #1 memory fixes + Phase 1 UI fixes + Phase 2 audit fixes to studio testers.
- [ ] **REL-2 — Manual DAW host sign-off (`docs/HOST_TESTS.md`)**: Logic Pro (Apple Silicon & Intel) and FL Studio (Windows & macOS) — 16× Stereo Multi-Out fallback, 20× open/close, scaling, MIDI learn, undo, 10-instance memory stress test, Windows <-> macOS project portability & relink.
- [ ] **REL-3 — Real studio multi-mic sample testing (`SPEC Q5`)**: validate import pipeline, auto-detection, phase alignment, and loudness calibration on 2–3 real client drum kits.
- [ ] **REL-4 — Import Wizard hallway test (`docs/HOST_TESTS.md`)**: 3 first-time users completing an end-to-end import within the 10-minute target.
- [ ] **REL-5 — `v1.0.0` launch gate (`SPEC §18.4`)**: confirm JUCE commercial licence tier (`Q20`), final signed & notarised installers on both OSes, and publish `v1.0.0`.
