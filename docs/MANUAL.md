# DrumBlend — User Manual & Quick Start

DrumBlend is a 16-pad multi-mic drum sampler plug-in (VST3, AU, Standalone) built for musicians and engineers who record their own drums with multiple microphones. Import your multi-mic takes once, then blend microphones freely (e.g. condenser, dynamic, ribbon, overheads, room) while keeping phase relationships intact.

---

## 1. Installation

DrumBlend ships with **no sample content**. Libraries, presets, and settings are created in your user account on first run.

| Platform | Formats & Locations |
|---|---|
| **Windows (x64)** | VST3 → `C:\Program Files\Common Files\VST3\DrumBlend.vst3`<br>Standalone & CLI → `C:\Program Files\<Company>\DrumBlend\` |
| **macOS (Universal)** | AU v2 (Logic Pro) → `/Library/Audio/Plug-Ins/Components/DrumBlend.component`<br>VST3 → `/Library/Audio/Plug-Ins/VST3/DrumBlend.vst3`<br>Standalone → `/Applications/DrumBlend.app`<br>CLI → `/usr/local/bin/drumblend-import` |

- **Uninstalling** removes only the installed binaries. Your libraries, imported audio, presets, settings, and original recordings are never deleted.

---

## 2. Quick Start (5 minutes)

1. **Insert DrumBlend** on an instrument track in Logic Pro or FL Studio (or launch Standalone).
2. **Import your recordings:**
   - Drag and drop a folder of multi-mic drum recordings anywhere onto the DrumBlend window, **or**
   - Click **Import your recordings…** on the empty Kit view (or **Import…** in the Browser).
3. If your file naming is recognised with high confidence and no errors need your decision, click **Import with recommended settings** on the Source step to build your library in one step. Otherwise step through **Map → Mics → Layers → Validate → Analyse → Review → Write**.
4. **Load sounds onto pads:** open the **Browser** tab and drag sounds onto pads (or double-click a sound, or use the header preset menu → **Fill empty pads from the library**).
5. **Play:**
   - Default MIDI notes are **36–51** (C1–D#2 in Logic `C3 = 60`; C3–D#4 in FL Studio `C5 = 60` — change the display convention in **Settings → Display → Note names**).
   - You can also click pads directly (clicking higher on a pad plays louder).
   - *Logic Pro note:* Logic only calls the instrument when the track is playing, selected, or record-armed ("Live" mode), so clicking pads on an unselected track will stay silent until you select the track.

---

## 3. Importing Recordings

Your source recordings are **never modified**. DrumBlend stores timing, polarity, level trim, DC offset, and fade repairs as metadata in the library folder (or copies audio into the library folder if you choose **Copy into the library folder**).

### Supported source files
- WAV, AIFF, or FLAC (mono or stereo), 44.1–192 kHz, 16/24-bit PCM or 32-bit float.
- One audio file per microphone per hit, recorded simultaneously across mics.

### The 8 Import Wizard steps
1. **Source:** pick the folder (sub-folders are scanned recursively). Load a saved `.dbimport` profile or resume a saved `.dbsession` here.
2. **Map:** verify how each file path is parsed into `{sound}`, `{mic}`, `{layer}`, `{rr}`, and `{category}`. Toggle **Regex** for raw `re:` expressions with named capture groups, or select individual files and click **Assign selected…**.
3. **Mics:** review detected microphones, mono/stereo badges, names, colours, kinds (*close / overhead / room / other*), default blend weights, reference mic, and order.
   - Drag a file token onto a mic card to merge aliases; drag one token onto another to build an L/R stereo pair.
   - Use **Same mics as** to map onto an existing library's mic IDs so kits can mix sounds from multiple libraries in the same 8 mic slots.
4. **Layers:** inspect the interactive loudness scatter plot (measured before full analysis) with draggable cluster boundaries and a 1–127 draggable velocity range preview bar. Choose layer source (*File names*, *Sub-folders*, or *Loudness*), apply or save reusable **Templates** (all sounds or per category), and use **Merge**, **Split**, **Rename…**, **Order by loudness**, **Exclude/Include hit**, and **Move hit…** per sound.
5. **Validate:** inspect the 18 automatic quality checks grouped **By check** or **By sound**. Expand **Technical details** to see per-file measurements and double-click any finding to jump straight to that sound in Review. Errors wait for your explicit choice; warnings apply their recommended fix automatically unless overridden.
6. **Analyse:** overview of measured trims, timing offsets, polarity, and confidence per sound and mic.
7. **Review:** browse the **Sound × Mic availability matrix** on the left, audition individual takes or solo mics, inspect the multi-mic onset waveform overlay, edit per-mic **Trim / Offset / Confidence / Polarity**, and adjust per-hit **Take correction** (`Hit offset`, `Hit gain`, `DC`, `Ø`).
8. **Write:** choose **Use the recordings where they are** (fastest, zero disk duplication) or **Copy into the library folder** (portable, optional sample-rate conversion — 48 kHz consolidation is recommended for 96/192 kHz sources to halve kit RAM). Save your `.dbimport` profile for future sessions and click **Start**.

> For batch/scripted imports, the `drumblend-import` CLI runs the exact same pipeline and produces byte-identical manifests from the same `.dbimport` profile. See `docs/IMPORT.md`.

---

## 4. Playing, Blending & Mixing

### Kit View
- **Pad Grid (16 pads):** click to select and audition; right-click to rename, colour, copy/paste, clear, edit **Notes and channel…** (up to 4 MIDI notes + MIDI channel), **MIDI learn note**, or **Locate library…** if a library moved.
- **Velocity × Mic Map:** shows every velocity layer, live trigger marker, and per-layer mic blend bar. Drag zone boundaries (Shift = fine), double-click to type exact values, disable/lock layers, shape the **Velocity curve**, and adjust **Intra-layer dynamics** and **Crossfade**.
- **Mic Blend Panel:**
  - **Linked mode:** shares sum to 100%; choose **Smart** (loudness-neutral using measured inter-mic correlation), **Equal power**, **Compromise**, or **Linear**. Drag the 2D **Blend Pad** puck (Shift snaps to an edge for a 2-mic blend; double-click a corner for 100%).
  - **Free mode:** independent mic faders (−∞ to +6 dB) with no automatic normalisation.
  - **Per-layer blend:** select any layer row in the Velocity × Mic Map and enable **Override** to give soft/loud hits their own microphone balance.
- **Playback controls:** Pitch (**Tune** / **Fine**), **Start**, Envelope (**Attack**, **Hold**, **Decay**, **Release**), **Trigger** (*One-shot / Gate*), **Round robin** (*Cycle / Random / Off*), **Polyphony**, **Choke group / Choke ms / Self-choke**, **Output** bus, **Alignment** (*Library / As recorded / Custom*), and **Tight timing** (pre-roll).

### Mixer View & Multi-Output Routing
- **16 Pad Strips** (optional Mic Rack, Pan, Stereo Width, Polarity `Ø`, Mute, Solo, Fader, Meter, Output selector), **Mic VCA Strips** (global mic level, Mute, Solo, and **Purge**), and **Master Strip** (Main bus only, peak/RMS meter, phase correlation meter, momentary LUFS).
- **Control shortcuts:** drag (Shift = fine), double-click = reset to default, Ctrl/Cmd-click = type value, mouse wheel = step, Alt/Option-click on Solo = exclusive solo, right-click = **MIDI learn**.
- **Multi-output setup:**
  - **Logic Pro:** insert DrumBlend as **Multi Output (16x Stereo)**, route a pad to **Aux 2–16**, and click `+` on the instrument channel strip in Logic's mixer to create the aux strips.
  - **FL Studio:** open the wrapper's **Processing** tab, enable the desired outputs, and assign mixer insert offsets.
  - If a pad is routed to an aux bus that the host has not enabled, it automatically plays on **Main** with a warning indicator.

### Align View
- Inspect sample-locked mic waveforms and their sum for any layer and take.
- Drag a mic's timing offset (Shift = fine), toggle **Ø** polarity, run **Auto-align** (correlation or onset), and **A/B** compare aligned vs *As recorded* (level-matched).

---

## 5. Managing Libraries & Editing Microphones

Open **Settings → Libraries** to manage all registered libraries across every open instance:
- **Import…**, **Add existing…**, **Add sounds…** (into the same mic set), **Re-import** (incremental — only changed sounds re-analyse), **Convert…** (reference ↔ consolidated), **Relocate source…**, **Rename…**, **Report**, and **Remove…** (never deletes your original recordings).
- **Edit mics…** lets you update display names, short names, colours, kinds, default blend weights, reference mic, and mic order **without re-importing** — active kits and mixers update live. Use **Change IDs / channels (re-import)…** inside that dialog if you need to change stable mic IDs or mono/stereo layout.

---

## 6. Memory Management & Performance

DrumBlend keeps loaded kit samples in RAM so playback is instant and dropout-free even on slow or external drives.

- **Header RAM indicator** shows process-wide usage vs your budget (`RAM used/budget`), shared across all DrumBlend instances in the same host process.
- **Settings → Memory:**
  - **Storage format:** **Float32** (fastest, 4 B/sample), **Int24 (−25%)** (bit-exact for 24-bit sources), or **Int16 Eco (−50%)** (TPDF-dithered once at load).
  - **Memory budget:** defaults to 50% of physical RAM (min 1 GB); configurable up to 32 GB. A warning appears above 70% of physical RAM.
  - **Over-budget dialog (editor open):** offers *Switch to Int24 / Int16 Eco*, *Keep 2 RRs/layer*, *Purge 0% mics*, *Load anyway* (up to 85% hard limit), or *Cancel*.
  - **Over-budget policy (headless session load > 85% RAM):** applies your saved policy (default: *2 RRs then Int16*, never dropping velocity layers) and shows a banner when the editor opens.
  - **Breakdown:** displays per-pad and per-mic RAM usage.
- **Manual Mic Purge (Mixer):** click **Purge** on any Mic VCA strip to unload that microphone's audio from RAM on all pads (with confirmation if active > 0%). Purged mics stay silent even if automated, show a **Purged - click** badge, and reload immediately when clicked again.

---

## 7. Presets, Undo/Redo & MIDI Learn

- **Header preset bar:** step through **Starter kits** and **Your kits** with `<` / `>`, click the preset name for **Save kit as…**, **Fill empty pads from the library**, **Mixes**, and **Show presets folder**. A `*` indicates unsaved edits.
- **Undo / Redo:** 100-step undo history for kit and parameter edits (`Ctrl/Cmd+Z`, `Ctrl/Cmd+Shift+Z` / `Ctrl+Y`).
- **MIDI Learn:** right-click any automatable fader/knob/button → **MIDI learn** and move a hardware controller; right-click any pad → **MIDI learn note** and strike a drum pad. Mappings are saved with your kit and DAW project.
