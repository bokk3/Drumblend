# Host tests

Manual host test log (SPEC §17.3). One row per run. Result: ✅ pass · ⚠️ pass with notes · ❌ fail.

| Date | Build | Host + version | OS / CPU | Format | Checklist items | Result | Notes |
|---|---|---|---|---|---|---|---|
| | | | | | | | |

## M0 smoke test (skeleton)

1. Host scans the plug-in without errors (FL: *Options → Manage plugins → Find plugins*; Logic: *Plug-in Manager*, AU passes validation).
2. Insert DrumBlend on an instrument track / FL channel. The editor opens (dark window with "DrumBlend" and the version).
3. Resize the editor; close and reopen it: the size is remembered.
4. Save the project, reopen it: the plug-in loads, the size is still remembered.
5. Automation list shows the parameter groups *Pad 1 … Pad 16*, *Mics*, *Master* (313 parameters).
6. Logic: the track's instrument slot offers *DrumBlend → Stereo* and *Multi Output (16x Stereo)*.
7. FL: the wrapper's *Processing* tab lists outputs *Main* and *Aux 2 … Aux 16*.

## M2 playback smoke test

1. Import a few sounds (`docs/IMPORT.md`), insert DrumBlend, *Open library...*, put sounds on pads 1–4 (double-click).
2. Play notes 36–39 from the piano roll / a controller: soft notes play soft layers, hard notes hard layers; repeated notes cycle through the takes.
3. Mic blend sliders: 100 % of one mic, then 50/50 of two — no level jump of more than a few dB (loudness-neutral blending arrives in M3), no flanging.
4. Alignment *Library aligned* vs *As recorded*: the difference is audible on spaced mics, never a delay of the whole hit.
5. Choke: put two sounds in the same choke group; the second cuts the first without a click.
6. Change the buffer size and sample rate during playback; bounce/export right after opening the project (no missing hits, ST-09).
7. Save, close, reopen: the pads reload their sounds and settings.

## M1 import smoke test (real recordings)

Run from `build/drumblend-import_artefacts/Release/`; see `docs/IMPORT.md` for details.

1. `drumblend-import detect <folder> --write-profile test.dbimport`: the proposed pattern matches (close to) 100 % of the files; mic names and stereo pairs look right.
2. `drumblend-import validate <folder> --profile test.dbimport --report report.html`: read every check in the report. Note any that look wrong for these recordings (false alarms or misses) in this log.
3. Check the calibration table: trims plausible, polarity as expected, alignment values within the physical distance between the mics.
4. `drumblend-import import <folder> --out <library> --profile test.dbimport`, then the same command again: the second run reports all sounds as unchanged.
