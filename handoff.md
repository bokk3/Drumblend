# DrumBlend — handoff

Snapshot (2026-12-29): `main` holds the work up to `de9458b` (tag `v0.2.0-studio.2`), the memory fix `304525e` (PR #1, D-0062) and the docs commit that added `AUDIT.md` and this file. CI on `304525e` passed on Windows and macOS (153/153 tests). Run `git status` and `git log` before you start; they are the source of truth, not this file.

Read first: `SPEC.md` (requirements, IDs like `IMP-04`, milestones in §19), `docs/DECISIONS.md` (every choice the spec left open, `D-0001` … `D-0062`), `docs/ARCHITECTURE.md` (code map), `docs/HOST_TESTS.md` (manual DAW checklists) and `AUDIT.md` (code audit of engine, memory and state; see §6 for what is still open).

## 1. What the product is

A JUCE 9 multi-mic drum sampler, VST3 (Windows, macOS) and AU (macOS, needed for Logic), with a Standalone build. The client is the end user: no sound ships. Each user imports their own multi-mic recordings (one file per mic per hit) with the in-plugin Import Wizard, and plays them on 16 pads with a virtual mixer (mic blend, phase alignment, pan/width, 16 stereo aux outputs). Target hosts: Logic Pro and FL Studio. Name, company and plug-in codes are placeholders (`CMakeLists.txt`, `DB_*`, SPEC Q11).

## 2. Status

| Milestone | State |
|---|---|
| M0 skeleton | done; the plug-in loads in Logic and FL: **not confirmed by hand** |
| M1 library model & import core | done; needs 2–3 real client sounds |
| M2 core engine | done |
| M3 blend & phase | done |
| M4 mixer engine | done; **Logic and FL multi-out not checked by hand** (HOST_TESTS "M4") |
| M5 GUI | done; **not checked by hand in hosts** (HOST_TESTS "M5 GUI") |
| M6 state & workflow | done; host checks owed (HOST_TESTS "M6") |
| M5b import wizard & library registry | done (all `D-0054` & `MIC-10` software gaps closed in `D-0058`); hallway test owed |
| M7 memory & edge cases | done (`D-0059`, `T-MEM-1..6` passing; audit fixes in `D-0062`); 10-instance & over-budget host checks owed (`HOST_TESTS` "M7") |
| M8 hardening & release | packaging, CI signing/notarisation hooks, manual & notices done (`f4c96ac`, `D-0060`); awaiting branding, signing certs, JUCE licence tier, and manual host sign-off (§18.4) |

The spec's stop-for-review rule applies: after each milestone, build, run tests, write a short report, and stop for the user's review.

## 3. Build and test

Windows (what the user uses):

```
git clone --recurse-submodules https://github.com/bokk3/Drumblend drumblend
cd drumblend
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

macOS: `-G Xcode`. Release builds use LTO and are slow locally; CI turns LTO off except on `v*` tags (D-0024).

- The full suite has 153 test cases. Last full run: CI on `304525e`, 153/153 on Windows and macOS. The `[.screenshots]` and `[.benchmark]` tags were last run locally on `f3ce3f2`, before the memory fix.
- Run tests through ctest when checking names: ctest on Windows cannot match non-ASCII test names, so **every `TEST_CASE` name must be ASCII** (two tests silently never ran before this rule).
- Screenshots: `DrumBlendTests "[.screenshots]"` with env `DRUMBLEND_SCREENSHOTS=docs/screenshots` (hidden tag; writes PNGs of every view and the wizard steps). Current images are committed in `docs/screenshots/`.
- Tests redirect every user-data location to a temp folder (`tests/JuceTestEnvironment.cpp`): settings file, presets, library registry, Documents. Keep it that way; never let a test touch the real user folders.

## 4. Rules that CI enforces (break these and CI goes red)

- **clang-format 21.1.8** on all of `source/`, `tests/`, `tools/`: `clang-format --dry-run --Werror`. Install that exact version (e.g. the pip wheel `clang-format==21.1.8`) and run `-i` before committing. Local clang-format is often a different version and will disagree.
- **Warnings are errors** for our sources on both platforms (`drumblend_strict_warnings`; `/WX` on MSVC, `-Werror` on clang). JUCE itself is not affected.
- **macOS clang** runs `-Wfloat-equal`: do not compare floats with `==` in tests or code; use `Approx` or a tolerance. This is what broke the first M4/M5 macOS build; the warning fires inside Catch2 headers, so local clang-tidy does not always show it.
- **Catch2 tests on Windows**: ASCII names only (see §3).
- CI cancels an older run on the same branch when a newer push arrives.
- A local clang-tidy pass is documented in `README.md` ("Checking clang warnings on Windows"). Its binary lives in the VS LLVM folder; the tidy build dir is `build-tidy/`.

## 5. Code map (short)

- `source/engine/` — audio: `DrumEngine` (process, voices, ramps, mute/solo, routing, meters), `Voice`, `Interpolator`, `Velocity` (layers, round robin), `Blend` (laws, Smart), `PhaseAnalysis` (auto-align, covariance), `Mixer`, `Metering` (+ K-weighted LUFS), `Preview` (renders a hit through a private engine), `KitSnapshot` (publishes kit to the audio thread).
- `source/state/` — `KitManager` (kit tree, loading, pre-load RAM estimates, over-budget handling, manual mic purge, trigger-prioritised load order, portable references / relink, MIDI-learn map, zones, copy/paste), `MemoryManager` (process-wide shared sample cache and RAM budget accounting), `Parameters` (313 frozen automatable params), `Settings` (per-machine `settings.json` incl. storage format, memory budget, over-budget policy), `Migration` (schema 1→2), `UndoHistory` (100-step undo of kit + parameters), `Presets` (kit/mix/blend presets, starter kits, auto-fill), `PreviewService`, `BlendCommands`.
- `source/library/` — library model, JSON manifests (`ManifestJson`), `LibraryRegistry` (`libraries.json`, live across instances, offline detection), `SafeNames`.
- `source/import/` — import core shared by CLI and wizard: `SourceScanner`, `PatternDetector` (naming auto-detect), `TokenPattern`, `MicSetup`, `LayerSetup`, `ImportPlan`, `ImportAnalysis` (the QA checks), `HitAnalyzer`, `Importer` (`runImport`), `ImportSession` (wizard model over `runImport`), `LibraryWriter` (transactional write, `ImportLock`), `ImportReport`, `ImportProfile`, `DemoLibrary` (synthetic test data with known faults).
- `source/gui/` — editor: `PluginEditor` (top), `Header` (view tabs, preset bar, undo/redo, status bar), `KitView` (pads, velocity × mic map, mic blend, playback), `MixerView`, `AlignView`, `BrowserView`, `SettingsPanel` (includes the library manager), `ImportWizard` + `WizardPages` (eight steps), `Controls` (`ValueControl`, the one fader/knob/bar used everywhere), `Meters`, `LookAndFeel`, `Theme.h`, `Strings.h` (every user-visible string), `Dialogs`, `EditorContext` (selection, frame clock, listeners).
- `source/PluginProcessor.*` — buses (Main + 15 aux), state save/restore (`DrumBlendState`), presets, MIDI learn (applied on the audio thread), registry hookup.
- `tools/drumblend-import/` — CLI with the same pipeline.
- `tests/` — Catch2. `EngineRig.h` (render rig, demo library), `Fixture.h`, `fixtures/state-v1.xml` (stored schema-1 state for migration test).

Key invariants:
- Real-time rules (SPEC §15.1): no allocation, locks or I/O on the audio thread. Parameter/kit changes reach the engine through `SnapshotStore` and atomics. `ST-09` (offline render waits for loads) is the one allowed wait.
- Parameter IDs and order are frozen (`PAR-01/02`, P-6). Only append with a new version hint.
- Import is non-destructive: source files are never modified.

## 6. Known gaps and open decisions

Open findings from `AUDIT.md` (read from the code, not reproduced; each entry there names a test that would prove it):
- **4 (medium):** changing a pad's sound cuts off the ringing voice (ENG-31).
- **5 (medium):** Auto-fill bypasses the memory budget.
- **6 (medium):** real-time safety check has gaps; SysEx allocates on the audio thread; no RTSan / ASan job in CI.
- **7 (low):** session restore reads manifests on the host's thread, against D-0047.
- **9 (low):** the loader uses 2 threads; the spec says cores - 1 (max 8).
- **Not audited yet:** import core, Import Wizard, the other GUI views, installers. The audit's "Not covered" list is the authority.

Findings 1-3 are fixed in PR #1, and 8 is handled by clearing the covariance cache when a pad has no sound.

**The published pre-release `v0.2.0-studio.2` does not contain the memory fix.** A new tag is needed before installers go to the client; tagging and releasing is the user's call.

From SPEC and `DECISIONS.md`, product-owner / manual release gates:
- **M8 release gate (§18.4):** final branding (Q11), JUCE commercial licence tier (Q20), Windows Authenticode & Apple Developer ID/notary secrets in GitHub Actions, and manual DAW host checklist sign-off in `docs/HOST_TESTS.md` (Logic Apple Silicon + Intel, FL Win, FL Mac).
- **M6 preset browser**: currently uses prev/next + hierarchical popup menu rather than a separate folder dropdown.
- Phase rotation (PH-17, v1.1): out of scope for v1 unless the client asks.
- **Inter + JetBrains Mono fonts** (§14.2): bundled via `drumblend_assets` (`D-0061`, SIL OFL 1.1).
- **Client data**: real recordings for threshold tuning (Q5); a library slice for import tests.

Milestones M0-M7, `D-0054`/`MIC-10`, the M8 installer scripts (`packaging/windows/DrumBlend.iss`, `packaging/macos/build_pkg.sh`), the CI release packaging/signing hooks (`.github/workflows/build.yml`), `docs/MANUAL.md` and `THIRD_PARTY_NOTICES.md` are on `main`.

## 7. Manual checks owed (cannot be done by an agent)

1. M4: insert in Logic as *Multi Output (16x Stereo)*, route a pad to Aux 3, verify, disable the output, verify fallback (`HOST_TESTS.md` M4).
2. M4/M5/M6: the host checklists (open/close 20×, resize, scaling, MIDI learn, save/reopen, undo in host).
3. Windows ↔ macOS project move (M6 item 9) and relink (item 10).
4. M5b hallway test with three people who have never seen the plug-in (10-minute target). Protocol in `HOST_TESTS.md`.
5. Import while the transport plays, and two instances importing (M5b items 3 and 4).
6. M7: 10 instances with the same kit (item 11) and over-budget dialog / headless policy (item 14) in Logic and FL Studio (`HOST_TESTS.md` M7).

## 8. Working rules agreed with the user

- **Always commit completed, verified work locally** on the working branch once builds, tests, and `clang-format==21.1.8` are green. Still ask before pushing to remote.
- Branch hygiene: the user wants merged branches deleted (local and on GitHub).
- Document every decision the spec leaves open in `docs/DECISIONS.md` with the next free `D-` number (next: **D-0063**; `D-0061` and `D-0062` appear in swapped order in the file). Log deviations there too.
- Keep the spec's requirement IDs in code comments and commit messages where they help traceability.
- Commit messages end with the `Co-Authored-By` line the harness gives you; PR bodies end with the "Generated with Claude Code" line.
- Privacy: do not put the user's name, email, or project details in external requests (e.g. GitHub API bodies, web searches). Use generic client names.
- Language: the user writes in Dutch or English; answer in the language of their latest message.
- Tools: this repo is driven from PowerShell or Git Bash. Python scripts that edit sources must use `open(..., encoding='utf-8', newline='')` to keep LF endings and the UTF-8 characters (the `§`, `Ø`, `×` in sources and strings). Use `\xc2\xb7`-style escapes or `juce::String::fromUTF8` for non-ASCII string literals in C++.

## 9. Useful commands

```
git log --oneline -10
gh run list --branch main --limit 3
gh run view <id> --log-failed
ctest --test-dir build -C Release -R "<name>"
DrumBlendTests.exe "[library]"          # tags work too; use ctest for name matching
```

Local install of the Windows VST3 goes to `%LOCALAPPDATA%\Programs\Common\VST3` (`DrumBlend.vst3`), installed by the build.

## 10. Who to ask

The product owner is the user. Anything touching the client, branding, signing, licences, tags or releases, or pushing: ask the user first. This repository is **public**; keep client and personal details out of it.
