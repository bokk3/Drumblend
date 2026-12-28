# DrumBlend audit: engine, memory and state

Date: 2026-12-25. Code: `main` at `de9458b` (`v0.2.0-studio.2`).

**Method:** read against `SPEC.md` and `docs/DECISIONS.md`. Nothing was built or run, so every finding comes from reading the code. Each one lists a test that would prove it.

**Covered:** `source/engine` (not `Interpolator`, `Metering`, `Mixer`, `PhaseAnalysis`, `Blend`), `MemoryManager`, most of `KitManager`, `UndoHistory`, `PluginProcessor`, the over-budget dialog, CI, and the memory and real-time tests.
**Not covered:** the import core, the Import Wizard, the other GUI views and the installers.

## Summary

| # | Severity | Finding |
|---|---|---|
| 1 | High | Sounds are never freed from RAM after a kit, pad, format or purge change |
| 2 | High | With the editor open, an over-budget session restore or undo can lose the kit |
| 3 | High | Purging one mic or changing storage format silences pads until they reload |
| 4 | Medium | Changing a pad's sound cuts off the ringing voice (ENG-31) |
| 5 | Medium | The memory budget is not enforced for Auto-fill |
| 6 | Medium | The real-time safety check has gaps; SysEx allocates on the audio thread |
| 7 | Low | Session restore reads files on the host's thread, against D-0047 |
| 8 | Low | The covariance cache can match the wrong sound; fix together with 1 |
| 9 | Low | Loader uses 2 threads; the spec says cores - 1 (max 8) |

## Findings

### 1. Sounds are never freed from RAM (High)

- `SnapshotStore::collectGarbage` (`source/engine/KitSnapshot.cpp:44`) drops a sound only when its reference count is exactly 1.
- `MemoryManager::pruneUnused` (`source/state/MemoryManager.cpp`) drops a cache entry only when its count is 1 or less.
- An unused sound is held by both, so its count stays at 2 and neither lets go. Two plug-in instances that used the same sound block each other the same way.

**Effect:** every fully loaded sound stays in RAM until the plug-in instance is removed, or until a library change clears the cache. Switching to Int16 or purging a mic therefore *raises* memory use, because the old copy stays. The over-budget dialog's remedies do not work, and the budget fills up over a session.

**Since:** `0633127` (M7), which added the shared cache. It is in both `v0.2.0-studio` tags.

**Why the tests miss it:** T-MEM-5 ends with the comment "old sound is reclaimed" but never checks memory. The purge test checks `getLoadedBytes()`, which counts only sounds currently on pads.

**Fix:** in `SnapshotStore`, free a sound when no retained snapshot of that store refers to it and `activeVoices` is 0, instead of looking at the reference count.
**Test:** at the end of T-MEM-5, check that `processUsedBytes()` equals the bytes of the new kit only. Repeat for a format change and a purge.

### 2. An over-budget restore or undo can lose the kit (High)

`KitManager::setState` (`source/state/KitManager.cpp:189`) serves host session restore, presets and undo. With the editor open and the budget exceeded, it shows the dialog and returns without applying the kit.

- **Host restore:** the parameters are already replaced, but the kit is not. If the user cancels, or closes the editor first, the old kit stays. The next project save writes that wrong kit.
- **Undo:** `UndoHistory::apply` records the snapshot as current even though the kit was not applied.
- **Needless prompts:** the check compares total use with the budget even when nothing new has to load. After "Load anyway", every undo that touches the kit prompts again. Finding 1 makes this more likely.

**Fix:** apply the kit tree at once and let the dialog decide only how the audio loads. Skip the check when nothing new needs loading.
**Test:** set `onOverBudget`, restore a state over budget, cancel, and check that `getState()` returns the restored kit.

### 3. Purge and format changes silence pads (High)

`reloadAllAssignedPadsLocked` calls `startLoading`, which sets `loaded[pad]` to null for every pad. The next published snapshot then has no sound for pads that are still loading, so their notes are ignored. With a large kit, clicking "purge" on one mic mutes the kit during playback. That goes against P-10 ("never a dropout").

**Fix:** keep the old `SoundData` on the pad until the new one is ready, when the pad's sound has not changed.
**Test:** hold the loader, purge a mic, play a note on another mic, and check for output.

### 4. Changing a sound cuts the ringing voice (Medium)

ENG-31 says ringing voices finish on their old sound. The voice does keep the old audio, but `DrumEngine::computeTargets` takes its gains from the *new* snapshot. While the new sound loads the pad is empty, so all gains go to 0 and the voice fades out in 10 ms. The same happens after `clearPad`, or when the new sound has fewer layers.

ENG-31 is not mentioned in any test or decision.

**Fix:** when a voice's sound is no longer the pad's sound, hold its last gains.
**Test:** trigger a long hit, assign another sound, and check that the tail continues.

### 5. Auto-fill bypasses the budget (Medium)

`presets::autoFill` calls `assignSound` for up to 16 pads in a row. Each call compares the budget with bytes *already loaded*, but loading runs in the background, so sounds in the queue are not counted. A large library can go well over budget without a prompt.

If the dialog does appear, each new request replaces the previous one (`overBudgetOverlay` in `PluginEditor.cpp`). Only the last pad can still be loaded, while `assignSound` reports success for all of them.

**Fix:** count reserved bytes for queued loads, and give Auto-fill one combined estimate and prompt.

### 6. Real-time safety check has gaps (Medium)

- RT-07 and T-RT-1 require a RealtimeSanitizer job in CI. There is none. T-IMP-9 also asks for ASan/UBSan, which CI does not run.
- `tests/AllocationCounter.cpp` counts `operator new` only, not `malloc`.
- JUCE's `MidiMessageMetadata::getMessage()` calls `malloc` for messages longer than 8 bytes. Both `handleControllers` and `DrumEngine::process` call it for every event, so incoming SysEx allocates on the audio thread (RT-01).

**Fix:** skip events with `numBytes > 3` before `getMessage()`, and add an RTSan job on macOS.

### 7. Session restore reads files on the host's thread (Low)

D-0047 says restoring "never blocks on file I/O". Since M7, `setState` calls `estimateKitSwitchPeakBytes`, which reads the manifests of every sound not in the cache while holding the kit lock. On a slow or network drive this can stall the host. It also runs on undo.

### 8. The covariance cache is keyed by a raw pointer (Low)

`covarianceCache` recognises a sound by its address. `assignSound` does not clear it, so a new sound allocated at a freed address, with the same offsets, would reuse the old measurement. This is unlikely today because finding 1 keeps sounds alive. Fixing 1 makes it possible, so clear the cache in `startLoading`.

### 9. Loader threads (Low)

Section 7.1 specifies cores - 1 (max 8) loader threads. `KitManager.h` uses 2, at low priority. I found no decision that explains this. It may matter for the 3 s per GB load target.

## Test coverage

Every `T-*` test ID in the spec appears in the tests. Findings 1 and 6 show that a matching name does not always mean the pass criterion is checked.

## Suggested order

1. Findings 1 and 8 together, with the stronger T-MEM-5.
2. Findings 2 and 3, before the client uses large kits.
3. Findings 4, 5 and 6.
4. Audit the import core and wizard, which this pass did not cover.
