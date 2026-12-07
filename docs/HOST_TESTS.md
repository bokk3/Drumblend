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
3. Mic blend sliders: 100 % of one mic, then 50/50 of two — no flanging (loudness: see the M3 test).
4. Alignment *Library aligned* vs *As recorded*: the difference is audible on spaced mics, never a delay of the whole hit.
5. Choke: put two sounds in the same choke group; the second cuts the first without a click.
6. Change the buffer size and sample rate during playback; bounce/export right after opening the project (no missing hits, ST-09).
7. Save, close, reopen: the pads reload their sounds and settings.

## M4 mixer & multi-out test

Part of the M4 Definition of Done (§19): multi-out verified by hand in Logic and FL Studio.

1. **Logic**: insert DrumBlend as *Multi Output (16x Stereo)*. In the debug window route pad 1 to Aux 3, then add the aux channel strips in Logic's mixer (the + on the instrument's channel strip). Pad 1 plays only on the Aux 3 strip; the other pads stay on the main strip.
2. **Logic**: the same with the plain *Stereo* variant: pad 1 plays on the main output, and the debug window says "Aux 3 not active in host -> playing on Main".
3. **FL Studio**: wrapper → *Processing* → enable the outputs and send output 3 to its own mixer insert. Pad 1 on Aux 3 plays only there. Disable that output again: pad 1 falls back to Main.
4. Pan a pad hard left and right, and set width 0 % / 200 % on a pad with a stereo mic (e.g. overheads): no clicks while moving; 0 % sounds mono.
5. Mute and solo pads, and automate a mic VCA (`Mic n Level`): changes are smooth and read back exactly from automation.
6. Master level at −∞: Main is silent, pads on aux outputs keep playing.
7. Meters (text line in the debug window): pad and master peaks follow the playing; CLIP appears above 0 dBFS and stays latched.
8. Save, close, reopen: pad outputs are restored.

## M3 blend & phase smoke test

1. Law *Smart* (or *Library law*): sweep a pad from 100 % condenser to 50/50 ribbon + dynamic to 100 % ribbon while a loop plays. The loudness stays put (within about 1 dB); *Linear* dips and *Equal power* bulges on very different mics.
2. *Free*: each mic slider is a fader (0 dB at 75 %); adding a mic makes the pad louder, as expected.
3. Ø on one mic while the pad plays: the sound changes (thinner or fuller), no click. With two identical-sounding close mics, 50/50 with one inverted nearly cancels.
4. *Auto-align* on a pad with spaced mics: the status line lists an offset per mic; the attack gets tighter. *As recorded* again for comparison.
5. *Tight timing*: soft and hard notes, and all takes, start with the same feel; nothing gets late.
6. *Xfade 16*: notes around a layer boundary play both layers; with Tight timing forced on there is no flam.
7. Automate a mic weight in the DAW: the blend follows smoothly; the other mics' sliders do not move (normalisation is in the DSP, MIX-04).
8. Save, close, reopen: blend mode and law, polarity, custom offsets, Tight timing and crossfade are restored.

## M1 import smoke test (real recordings)

Run from `build/drumblend-import_artefacts/Release/`; see `docs/IMPORT.md` for details.

1. `drumblend-import detect <folder> --write-profile test.dbimport`: the proposed pattern matches (close to) 100 % of the files; mic names and stereo pairs look right.
2. `drumblend-import validate <folder> --profile test.dbimport --report report.html`: read every check in the report. Note any that look wrong for these recordings (false alarms or misses) in this log.
3. Check the calibration table: trims plausible, polarity as expected, alignment values within the physical distance between the mics.
4. `drumblend-import import <folder> --out <library> --profile test.dbimport`, then the same command again: the second run reports all sounds as unchanged.
