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

## M7 memory & edge cases test

Part of the M7 Definition of Done (§19): host checklist items 11 and 14 (§17.3).

1. **(11) Ten instances with the same kit**, in Logic and FL Studio: load the same library and kit across 10 tracks/channels. Verify in Activity Monitor / Task Manager and Settings → Memory that sample RAM is shared once across instances in the same process (note: out-of-process AU sandboxes in Logic share per process per MEM-12).
2. **(14) Over-budget behaviour**: lower Settings → Memory → *Memory budget* below the size of a kit, then load a kit with the editor open — verify the non-modal *Memory budget exceeded* dialog offers *Switch to Int24 / Int16 Eco*, *Keep 2 RRs/layer*, *Purge 0% mics*, *Load anyway*, and *Cancel*. Save a project, close the editor, reopen when exceeding the hard limit — verify headless over-budget policy applies without dropping velocity layers and displays the status banner when the editor opens.
3. **Storage formats (MEM-02)**: switch Settings → Memory → *Storage format* between *Float32*, *Int24 (−25%)*, and *Int16 Eco (−50%)* — verify pads reload cleanly, RAM readout drops by ~25% / ~50%, and audio stays clean.
4. **Manual mic purge (MXR-06, MEM-11)**: click *Purge* on a Mic VCA strip in Mixer — confirm when a pad uses it > 0%, verify RAM drops, strip shows *Purged - click*, raising weight or VCA automation stays silent, and clicking the badge reloads the mic.
5. **Changed/missing files after import (MEM-14/15)**: modify a referenced WAV's mtime, reload — verify pad shows *(changed)* and still plays; unplug/rename a library folder — verify pad shows *(missing)* and kit settings stay intact.

## M5b import & library test

Part of the M5b Definition of Done (§19).

1. **Hallway test** (the M5b DoD): three people who have never seen the plug-in each get a folder of multi-mic recordings and the instruction "make these playable in DrumBlend". Note for each: the time until they play the first pad (target: under 10 minutes), where they hesitated, and what they asked. Repeat for whoever fails after fixing what tripped them.
2. **Same result as the CLI:** import a real session in the wizard, then run `drumblend-import import <src> --out <other> --profile <library>/import-profile.dbimport`. The manifests (`*.json`) of both libraries are identical.
3. **(13) Import while the transport plays**, in Logic and FL Studio: no dropouts, the host stays responsive, *Cancel* stops the import.
4. **(15) Two instances:** import in instance A while instance B is open: B's Browser shows the new library at once; pads of B that were missing it are found.
5. **Drop a folder** onto the plug-in window: the wizard opens on it. Close it halfway: it offers to save the session; resume it from the Source step.
6. **Library manager:** add sounds from a second recording day into the library, re-import after adding a file, convert to *copied*, unplug the drive (the library shows as offline and comes back when plugged in), rename, remove (the recordings stay).

## M6 state & workflow test

Part of the M6 Definition of Done (§19): host checklist items 5, 9 and 10 (§17.3).

1. **(5) Save, quit, reopen**, in Logic and in FL Studio: set up two or three pads with layer overrides, a custom alignment, a polarity flip, routing to an aux, changed velocity ranges, a MIDI-learned CC and a resized editor. Save the project, quit the DAW, reopen: everything is as it was, and it sounds the same (bounce before and after: identical).
2. **(9) Move a project between Windows and macOS** (FL Studio): import the same recordings on both machines (or copy the library folder), add the library in the Browser on the second machine, open the project there. Every pad resolves; the status bar says how many pads were matched by name if the library ID differs.
3. **(10) Missing library → relink**: rename the library folder, reopen the project. Pads show "missing", every other setting is kept. Right-click a missing pad → *Locate library…* → the renamed folder: all pads load.
4. **Presets**: load the GM starter kit, *Fill empty pads from the library*, save as a kit, change something (the name gets a *), save, switch kits with < and >. Save and load a mix and a blend (Mic Blend panel → Blend…).
5. **Undo/redo**: undo a fader drag (one step for the whole drag), a blend change, a sound swap and a kit load; redo them. Note whether Ctrl/Cmd+Z reaches the plug-in in each host.
6. **MIDI learn**: right-click a fader → MIDI learn → move a controller knob: the fader follows, and the host records automation. Right-click a pad → MIDI learn note → hit a pad on the controller. Save and reopen: the mappings are still there.

## M5 GUI test

Part of the M5 Definition of Done (§19): clickable end to end in the hosts, editor performance in a real window.

1. **Open and close** the editor ten times in Logic and in FL Studio (also with the transport running): it opens at once, nothing flickers, no crash. The size and the view of the last session come back.
2. **Resize** by dragging the corner down to the minimum and up to full screen: every view reflows, nothing overlaps. Settings → Window scale 75 % … 200 %: sharp text and lines on a Retina / HiDPI screen.
3. **Kit view**: click pads at different heights (louder towards the top); arrow keys move the selection (note whether the host swallows the keys). Drag a sound from the Browser onto a pad. Right-click a pad: rename, colour, copy/paste, clear.
4. **Velocity × Mic map**: play a MIDI loop; the marker and the played layer light up. Drag a boundary (Shift = fine), double-click to type one, disable a layer, lock a layer, *Reset velocity ranges*. Click a layer, set Override, change its blend on the blend pad; the row's bar follows.
5. **Mic Blend**: drag the blend pad's puck (corners = 100 %, edge midpoints = 50/50, Shift stays on an edge, double-click a corner). The Mixer's mic rack shows the same values. Copy blend to all pads; paste blend.
6. **Mixer**: faders with drag / Shift-drag / double-click / Alt-click / Ctrl(Cmd)-click to type / wheel; Alt-click a solo (exclusive); mute and solo mic VCAs; routing boxes and the warning triangle (see the M4 test); master correlation and LUFS readout.
7. **Align view**: drag a mic's waveform (Shift = fine) and hear the difference with *Play sum*; A/B aligned / as recorded; *Auto-align*; *Reset to library*; Ø per mic.
8. **Browser**: add a library folder, filter by category, tag and search, preview by layer and by single mic (plays on Main at −6 dB, the next preview interrupts), load by double-click and by *Load to pad*, with and without *Keep pad blend when swapping*.
9. **Settings**: change pan law, quality, note names (FL users: C5 = 60), tooltips off/on. Open a second instance: it picks up the changes.
10. **Text input in hosts**: Ctrl/Cmd-click a fader and type a value, search in the Browser, rename a pad. FL Studio and Logic sometimes keep keystrokes for themselves; note any that do not reach the plug-in.
11. **GUI CPU**: Mixer view open, a dense loop playing on all pads: the host's process uses at most about 5 % more of one core than with the editor closed (Activity Monitor on macOS, Task Manager → Details on Windows).
12. **Accessibility** (spot check): VoiceOver (macOS) or Narrator (Windows) reads the names and values of faders, knobs and buttons.

## M4 mixer & multi-out test

Part of the M4 Definition of Done (§19): multi-out verified by hand in Logic and FL Studio.

1. **Logic**: insert DrumBlend as *Multi Output (16x Stereo)*. In the Kit view (Output) or the Mixer view (routing box at the top of the strip) route pad 1 to Aux 3, then add the aux channel strips in Logic's mixer (the + on the instrument's channel strip). Pad 1 plays only on the Aux 3 strip; the other pads stay on the main strip.
2. **Logic**: the same with the plain *Stereo* variant: pad 1 plays on the main output; the Mixer strip shows a warning triangle on its routing box and the Kit view says "Aux 3 not active in host → playing on Main".
3. **FL Studio**: wrapper → *Processing* → enable the outputs and send output 3 to its own mixer insert. Pad 1 on Aux 3 plays only there. Disable that output again: pad 1 falls back to Main.
4. Pan a pad hard left and right, and set width 0 % / 200 % on a pad with a stereo mic (e.g. overheads): no clicks while moving; 0 % sounds mono.
5. Mute and solo pads, and automate a mic VCA (`Mic n Level`): changes are smooth and read back exactly from automation.
6. Master level at −∞: Main is silent, pads on aux outputs keep playing.
7. Meters (Mixer view): pad and master meters follow the playing; the red clip LED lights above 0 dBFS and stays until clicked.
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
