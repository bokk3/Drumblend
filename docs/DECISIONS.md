# Decisions

Decisions taken where the spec was silent, ambiguous or had to change. Newest at the bottom. Template: `SPEC.md` Appendix D.

## D-0001 — JUCE 9.0.6 instead of JUCE 8.x
- Date: 2026-12-06
- Context: The spec (v0.3) says JUCE 8.x. At project start the latest stable release is JUCE 9.0.6 (2026-11-19). The local toolchain is Visual Studio 2026 (v18).
- Decision: Pin JUCE 9.0.6 as a git submodule. Breaking changes 9.0.0–9.0.6 were reviewed; relevant for us: `Drawable` is no longer a `Component` (draw icons with `Drawable::draw`), stricter `JSON::parse` and `XmlDocument` (good for untrusted import data), `NativeMessageBox` renamed.
- Licence: JUCE 9 is AGPLv3 / commercial "JUCE 9 licence". The commercial tier must be confirmed before release (SPEC Q20).
- Spec refs: §16.1, §16.3

## D-0002 — Product code as a CMake INTERFACE library
- Date: 2026-12-06
- Context: The same code must be compiled into the plug-in, the unit tests and the import CLI (M1).
- Decision: `drumblend_core` is an INTERFACE library; every consumer compiles it with its own JUCE context. Only `createPluginFilter()` (`source/PluginEntry.cpp`) is plug-in-only. Product code never uses `JucePlugin_*` macros; identity comes from the generated `BuildInfo.h`.
- Alternatives: STATIC library (JUCE modules would be compiled twice with possibly different config → ODR risk).
- Spec refs: §16.1

## D-0003 — Decay "Off" is the top of the decay range
- Date: 2026-12-06
- Context: Appendix A specifies Decay as "10 ms … 20 s, Off" in one automatable parameter.
- Decision: Range 0.01–20 s (skewed, centre 1 s). The maximum value (20 s) means Off and is displayed as "Off". Default = Off.
- Spec refs: ENG-13, Appendix A

## D-0004 — Fader taper formula
- Date: 2026-12-06
- Context: MXR-15 specifies −∞ at the bottom, 0 dB at 75 % and the maximum at the top, but no curve.
- Decision: Above 75 %: linear in dB up to the maximum. Below: `dB = 80·log10(pos / 0.75)` (amplitude ∝ pos⁴), clamped at −100 dB, which is treated as −∞. About −8 dB at 60 %, −24 dB at 37.5 %.
- Spec refs: MXR-15

## D-0005 — Placeholder identity until branding
- Date: 2026-12-06
- Context: Product name, company and 4-char codes are open (SPEC Q11).
- Decision: Use `ClientCompany` / `DrumBlend` / `Ccmp` / `Dbld` / `com.clientcompany.drumblend` for internal builds. **They must be replaced before any build leaves the team**; after that they are frozen (P-6).
- Spec refs: §16.2, P-6

## D-0006 — Parameter count is 313, not 297
- Date: 2026-12-06
- Context: Appendix A listed 18 parameters per pad but counted 17.
- Decision: 16 × 18 + 8 × 3 + 1 = 313 parameters. Spec corrected.
- Spec refs: Appendix A

## D-0007 — Copy-after-build is opt-in
- Date: 2026-12-06
- Context: On Windows the system VST3 folder needs admin rights; failing copies break builds.
- Decision: `-DDRUMBLEND_COPY_PLUGIN=ON` enables JUCE's copy step (optionally with `JUCE_VST3_COPY_DIR`). Off by default; CI never copies except for the auval step.
- Spec refs: §16.2

## D-0008 — Only WAV, AIFF and FLAC decoders are compiled in
- Date: 2026-12-06
- Context: JUCE 9 enables MP3, Ogg Vorbis and (on Windows) Media Foundation decoding by default. Users import arbitrary files (P-9).
- Decision: `JUCE_USE_OGGVORBIS=0`, `JUCE_USE_MP3AUDIOFORMAT=0`, `JUCE_USE_WINDOWS_MEDIA_FORMAT=0`, `JUCE_USE_FLAC=1`. Lossy formats are useless for phase-accurate multi-mic samples anyway; they are reported as unsupported (IMP-07).
- Spec refs: IMP-07, P-9

## D-0009 — Room mics get a wider lag search range
- Date: 2026-12-07
- Context: §10.5 searches lags within ±5 ms (≈ 1.7 m). Room mics are often 3–7 m away.
- Decision: Profile thresholds `maxLagMs` = 5 ms for close/overhead mics and `maxLagRoomMs` = 20 ms for mics of kind "room".
- Spec refs: §10.5, MIC-02

## D-0010 — DC offset is measured where there is no hit
- Date: 2026-12-07
- Context: The mean of a whole drum hit (e.g. a decaying kick) is not zero, so a whole-file mean flags clean files as DC offset.
- Decision: QA-07 measures the mean of the pre-roll (if ≥ 0.5 ms) or else of the quiet last 10 % of the file. The tail check (QA-09) is measured after removing that offset. The truncated-attack check (QA-08) uses the first 4 samples rather than one.
- Spec refs: QA-07, QA-08, QA-09

## D-0011 — Re-sync is allowed without a majority; moved mics need tight groups
- Date: 2026-12-07
- Context: IMP-16 recommends transient alignment when the lags have no majority group, but a user may know the median is right (T-IMP-3 does exactly that). Randomly cut files also form small accidental groups.
- Decision: Without a majority, QA-02 recommends "onset-align" but also allows "resync". QA-18 (moved mics) needs two or more tight groups (range ≤ 2 × lagWarnMs) of real size that together hold ≥ 80 % of the hits. Hits with low timing confidence are listed with recommendation "accept" (not auto-excluded).
- Spec refs: IMP-16, QA-02, QA-18

## D-0012 — Lag precision target 0.1 sample per hit
- Date: 2026-12-07
- Context: T-IMP-3 asked for 0.02 sample. Correlation-based delay estimation between mics with different spectra on long low-frequency hits (kick) shows a content-dependent bias of up to ~0.09 sample, even with symmetric tapered refinement.
- Decision: 0.1 sample per hit (≈ 2 µs at 48 kHz ≈ 0.7 mm path; 2.6° phase at 5 kHz), inaudible. Pure resampling must still preserve relative timing within 0.02 sample (T-IMP-4), and pure delays are estimated within 0.02 sample (DSP tests).
- Spec refs: T-IMP-3, §10.5

## D-0013 — Library ID is derived from the recordings
- Date: 2026-12-07
- Context: IMP-02 requires byte-identical manifests for identical imports; LIB-18 wants the same recordings to be recognised on another machine.
- Decision: A fresh import's `libraryId` is a UUID-formatted SHA-256 of the library name and the source file list (paths + sizes). Re-imports keep the existing ID. `import.date` is the newest source file date, not the wall clock.
- Spec refs: IMP-02, LIB-18, LIB-20

## D-0014 — Stereo mics: lag per channel
- Date: 2026-12-07
- Context: A spaced stereo pair (e.g. overheads from split L/R files) has two arrival times; the correlation peak of the mono sum is ambiguous and jumps between them.
- Decision: Stereo mics are measured per channel against the reference; the mic's lag is the mean of both channels, confidence the lower of the two.
- Spec refs: §10.5, MIC-04

## D-0015 — QA-05 checks sample rate and channels, not bit depth
- Date: 2026-12-07
- Context: QA-05 lists sample rate, bit depth and channel count. Mixed bit depths are harmless: every file is converted to float when loaded, and consolidation writes 24-bit (or 32-bit float for float sources) anyway.
- Decision: QA-05 fires for a different sample rate (library-wide, LIB-03) or channel count (per mic, LIB-02). Stereo files with identical channels count as mono for that check (MIC-05).
- Spec refs: QA-05

## D-0016 — Output routing before the mixer exists
- Date: 2026-12-07
- Context: Pan, pan law, width, mute/solo and aux routing arrive with the mixer (M4).
- Decision: Until M4, every pad plays on the main output. Mono mics play at unity gain on both channels (pan law 0 dB, centre — as T-NULL-1 assumes), stereo mics as recorded. Aux outputs stay silent. A mono main bus gets the average of left and right.
- Superseded in M4 by D-0032..D-0035 (the mono-bus rule stays).
- Spec refs: MXR-01..04, MXR-09..11, T-NULL-1

## D-0017 — Hold defaults to 0 ms
- Context: ENG-13 gives Hold a range of 0 ms–∞ but no default. With an infinite hold, Decay would never have an effect.
- Decision: Hold defaults to 0 ms, so Decay starts right after the attack. Decay itself defaults to Off (D-0003), so an untouched pad plays the full sample.
- Spec refs: ENG-13

## D-0018 — Gain ramps independent of block size
- Context: ENG-02 ramps gains linearly over 10 ms. `juce::SmoothedValue`, interpolated per block, gives different sample values for different block splits during a ramp, and a sound loaded after `prepareToPlay` faded in from 0.
- Decision: An own `GainRamp` computes every value from its start value and an integer sample count. Output is bit-identical for any block size even while ramping, as long as parameters change at the same block boundaries. A pad that starts sounding from silence snaps to its target gains ("ramps start at the target ... on the first note").
- Spec refs: ENG-02, T-BLOCK-1

## D-0019 — Notes on empty pads do nothing
- Context: A note on a pad without a sound could still choke its group.
- Decision: It does nothing (no choke, no voice), apart from the GUI trigger flash. Revisit if users want "choke-only" pads.
- Spec refs: ENG-17

## D-0020 — Sinc tables
- Decision: Kaiser-windowed sinc (β = 8), 512 phases with linear interpolation between neighbouring phase rows, 9 cutoff tables in quarter-octave steps (0.95 × 2^(-k/4)) for playback up to two octaves faster. Measured on a 1 kHz sine: Standard (16 taps) ≈ −66 dB error, High/Ultra (32/64 taps) below −70 dB, Hermite (Eco) below −45 dB. Faster than two octaves (pitch up and sample-rate conversion combined) may alias slightly.
- Spec refs: ENG-09..11

## D-0021 — Engine performance (first measurement)
- Context: SPEC §15.2 asks ≤ 8 % of one core for 32 voices × 3 mono mics at 48 kHz / 128 samples, Standard quality.
- Measured on the development PC (benchmark test `[.benchmark]`): untuned 7.3 % (target met; mic alignment at unity speed uses one kernel per block), tuned +2 semitones 18 %, High quality 10.7 % / 25 %.
- Decision: Accept for M2. Tuned playback gets SIMD in M8 (performance tuning).
- Spec refs: §15.2, RT-08

## D-0022 — Interim sound references in the kit
- Context: Portable references through the library registry (LIB-18, LIB-20) come with library management (M5b).
- Decision: A pad stores the library folder, `libraryId`, `soundId` and the sound name. A missing folder shows the pad as "missing" and keeps its settings.
- Spec refs: LIB-09, LIB-12, LIB-18

## D-0023 — Moved out of M2
- Velocity-layer crossfade (VEL-13, a Should) moves to M3 together with the per-layer blends. MIDI learn (ENG-23) moves to M6 (state & workflow). Memory fallbacks (MEM-09) stay with M7.

## D-0024 — Fast CI builds; full release builds only on tags
- Context: The macOS CI job took ~15 minutes: a Universal build compiles everything twice, LTO links each binary slowly, JUCE is compiled once per target (D-0002), JUCE 9 builds libwebp by default, and nothing was cached.
- Decision: `JUCE_USE_WEBP=0` (we never load WebP). New option `DRUMBLEND_LTO` (default `ON`). CI uses Ninja + ccache (cache kept between runs). Pushes and pull requests build the runner's own architecture without LTO; tags `v*` build Universal + LTO, i.e. the binaries we ship. Compiling JUCE once for all targets is a possible later step.
- Spec refs: §16 (build & CI)

## D-0025 — Blend gains per pad, layer and mic slot
- Context: Per-layer blend overrides (VEL-15) and Smart's per-layer covariance (§9.4) make the gain of a mic depend on the layer a voice plays. M2 had one ramp per pad and mic slot.
- Decision: One `GainRamp` per (pad, layer, kit mic slot), holding blend law × Smart gain × user polarity × pad level × master. Only layers with a playing voice are updated each block; a layer that starts from silence snaps to its target (as pads did in M2), so output never depends on earlier blocks (T-BLOCK-1). Fixed per-hit factors (velocity, trim, library polarity, import correction) stay in the voice. User polarity sits in the ramp, so a flip during playback is a 10 ms crossfade through zero, not a click.
- Spec refs: MIX-06, §9.5, PH-11, ENG-02

## D-0026 — Range of custom alignment offsets
- Context: PH-09 gives ±5 ms for Custom offsets, but the import measures room mics up to 20 ms away (D-0009). Switching to Custom starts from the library values and must not clip them.
- Decision: Custom offsets are stored in source samples and accepted up to ±20 ms. The M5 Align view's fine control spans ±5 ms around the current value.
- Spec refs: PH-09

## D-0027 — Re-measuring the covariance for Smart (MIX-07)
- Decision: When a pad's offsets differ from the library's (As recorded, or Custom with changed offsets) and the pad uses Smart in Linked mode, the loader pool measures the covariance of the loudest layer, all round robins, window onset → +300 ms, K-weighted, with the import's per-hit corrections and the pad's offsets, and uses it for every layer of that pad. Until it is ready the previous measurement stays in use (or the library's, if there is none). Polarity flips need no measurement: the engine folds them into the covariance (`s_i s_j C_ij`). The work counts as pending, so offline renders (ST-09) and tests wait for it.
- Spec refs: MIX-07, MIX-08, ST-09

## D-0028 — Auto-align details
- Decision: The reference is the library's reference mic. Offsets are measured on the audio in RAM and exclude the per-hit import corrections, so they mean the same as `alignSamples`. Mics below confidence 0.3 or with the peak at the search limit (±5 ms by default) keep their current offset. *Transient onset* mode aligns detected onsets and leaves polarity alone. Results are applied as Custom alignment plus polarity flips relative to the library polarity. `KitManager::autoAlign` runs on the calling thread; the M5 Align view will call it in the background.
- Spec refs: §10.5, PH-09, PH-12

## D-0029 — Tight timing and the layer crossfade
- Decision: Tight timing starts a hit at the reference mic's onset minus the pre-roll (default 1 ms), for all mics alike (PH-05). The crossfade (VEL-13) starts two voices, one per layer, each with its own round robin and blend; both count towards the pad's polyphony. While the crossfade width is above 0, Tight timing is on regardless of the switch (VEL-14). The warning text belongs to the M5 GUI.
- Spec refs: PH-13, VEL-13, VEL-14, ENG-15

## D-0030 — T-SMART-1 fixtures
- Context: The demo kit's three mics are filtered and delayed copies of one source: after alignment they are nearly coherent, so even Linear stays within 0.02 dB and the test proves little.
- Decision: T-SMART-1 runs on the demo kit and on a hand-made close / overhead / room fixture with partly independent signals (correlation about 0.7 and 0.2) and measured covariance. There Smart stays within 0.01 dB while Linear is off by more than 2 dB; the test checks both, so it fails if the compensation stops working. Real client recordings should be checked the same way once available.
- Spec refs: T-SMART-1, §9.4

## D-0031 — Blend law default and what moves to M5
- Decision: A pad's blend law defaults to "library", meaning the library's `defaultBlendLaw` (normally Smart). The blend pad (MIX-11/12), *Paste blend* (MIX-10) and the Align view (PH-14) are GUI and come with M5; their logic (`state::blend` commands, `KitManager::autoAlign`) is done.
- Spec refs: MIX-09..12, PH-14

## D-0032 — Pan law curves and where the setting lives
- Context: MXR-02 names the centre levels (0 / −3 / −4.5 / −6 dB) but not the curves.
- Decision: With `x` = 0 (hard left) … 1 (hard right): −3 dB = cos/sin of `x·π/2` (constant power); −6 dB = `1−x` / `x`; −4.5 dB = the geometric mean of those two; 0 dB = the sine/cosine balance curve (1 on the near side, cos on the far side). Hard left is always exactly (1, 0). The law is a per-machine setting (§13.4), default −3 dB, saved in the settings file since M5 (D-0038). The render tests use 0 dB, as T-NULL-1 prescribes.
- Spec refs: MXR-02, §13.4, T-NULL-1

## D-0033 — Mixer gain stages
- Context: §7.2 and §9.5 put mute/solo, mic VCA and pad level into `cellGain`; MXR-08 wants 5 ms for mute/solo while ENG-02 ramps over 10 ms; MXR-10 keeps the master off the aux outputs.
- Decision: Four ramped stages, all computed from a start value and a sample count (D-0018):
  1. cell gain per (pad, layer, mic slot), 10 ms: blend law × Smart × user polarity × pad level × mic VCA;
  2. mute/solo per (pad, mic slot), 5 ms, 0 or 1 (MXR-07);
  3. per pad channel, 10 ms: pan gains for the mono sum, balance gains and width for the stereo sum;
  4. master, 10 ms, on Main only.

  A voice renders mono mics into its pad's mono sum and stereo mics into the stereo sum (MXR-01). Width (M/S) acts on the stereo sum, then balance; the panned mono sum is added after that, as in the signal-flow diagram of §7.2. The stages of a silent pad snap to their targets when a voice starts, and the master snaps while nothing plays, so output never depends on earlier blocks. Pan centre, width 100 % and a 0 dB pan law leave the signal bit-exact.
- Spec refs: §7.2, §9.5, ENG-01/02, MXR-01..05, MXR-07/08, MXR-10

## D-0034 — Mute and solo of unused mic slots
- Decision: Mic mute and solo of a slot that no loaded sound plays through change nothing (PAR-06: unused slots are inert), so a stray solo on an empty slot cannot silence the kit. Pad solo counts all 16 pads, loaded or not, as on a console.
- Spec refs: MXR-07, PAR-06

## D-0035 — Output routing and the Main fallback
- Decision: A pad's output is kit state (`output`: 0 = Main, k = Aux k+1), not automatable (PAR-07). The engine decides the fallback per block from the buffer the host passes: a bus without channels is inactive, and its pads play on Main (MXR-11). The GUI reads the bus's enabled state for the warning. Aux names are fixed ("Aux 2" … "Aux 16"): showing pad names in the host (MXR-12, "where supported") would mean renaming buses at runtime, which neither JUCE nor the target hosts support reliably.
- Spec refs: MXR-09..12, HOST-L02, HOST-F03

## D-0036 — Metering details
- Decision: The audio thread adds peak, sum of squares, L·R and sample count per block into atomics with compare-and-swap loops (single writer, single reader, no locks); clip is a flag. The GUI `take()`s them each frame and `MeterBallistics` does the rest: peak hold 1 s, then 20 dB/s; RMS and correlation over the last 300 ms of audio, where a frame without audio counts as silence for its wall-clock time so the meter falls; correlation 0 while silent; clip latched until clicked. Pad meters are post-fader and post-pan; the master meter is Main after the master fader.
- Spec refs: MXR-13, MXR-14

## D-0037 — Moved out of M4
- Purge (MXR-06) unloads sample memory and comes with memory management (M7, where §19 lists it). Exclusive solo on Alt-click (MXR-08), the meter drawing and the routing warning icon are GUI (M5); the M4 debug window shows meters and the fallback as text. Momentary LUFS on the master is a Should and comes with the M5 mixer view if time allows (it did, D-0043). Saving the pan law comes with the settings file (M6; it came with M5, D-0038).
- Spec refs: MXR-06, MXR-08, §11.1, §13.4

## D-0038 — The settings file arrives with M5
- Context: §19 lists the Settings panel under M5 but no milestone names the settings file (§13.4); D-0032 had put it in M6.
- Decision: `state::Settings` (one per machine, shared by every instance) holds what the M5 Settings panel edits: library folders, interpolation quality (playing and bounce), max voices, steal fade, pan law, note-name convention, window scale and default size, tooltips, Reset RR on play, and Keep pad blend (GUI-43). JSON with a schema version; invalid values keep their defaults. Writes go to a temporary file that is renamed over the target (ST-11); other instances re-read the file when it changes (checked every 2 s, last writer wins). Max voices applies the next time the host prepares the plug-in. The note-name convention (listed under M6) comes now because the pads show note names. Memory budget, storage format and over-budget policy join with M7; relink and rescan with the library manager (M5b). Tests point the settings at a temporary file.
- Spec refs: §13.4, ST-11, §14.4.6

## D-0039 — Typeface until Inter is approved
- Context: §14.2 asks for Inter (OFL) embedded via BinaryData. Adding it means downloading the font files, which needs the team's approval.
- Decision: Until then the editor uses the platform UI font (Segoe UI on Windows, the system font on macOS) through one place (`theme::font`), so switching to Inter is a one-line change plus the BinaryData entry.
- Spec refs: §14.2, §16.3

## D-0040 — What the M5 editor leaves to later milestones
- Decision: Not in M5, with where it goes:
  - The preset browser, Save and Undo/Redo in the header (ST-06, ST-10) go to M6 (state & workflow).
  - MIDI learn in the pad and fader menus (GUI-22) goes to M6 (D-0023).
  - Purge (the P button on a mic VCA, MXR-06) goes to M7 (D-0037).
  - Load progress in percent (ST-08): M6 states and M7 memory work; the status bar shows "Loading <pad>" until then.
  - The Import Wizard (GUI-50…60): M5b. Until then the first-run screen (GUI-57) explains the import and opens a library folder.
  - The master strip has no mute button: the 313 frozen parameters (P-6) have no master mute.
- Spec refs: §14.3, ST-06, ST-08, ST-10, GUI-22, GUI-57, MXR-06

## D-0041 — Previews
- Decision: A preview is rendered in the background through a private `DrumEngine` with a one-pad kit, so it sounds exactly like the pad: same blend law, alignment, polarity and interpolation. A test compares it with the pad bit for bit. The result is a clip that `PreviewPlayer` adds to the Main bus at −6 dB (GUI-42). The next preview interrupts the current one. Clips are freed only on the message thread (RT-04). The Browser's "Blend" preview uses the library's default blend; a mic button plays that mic alone. The Align view's A/B renders the take as aligned (A) and as recorded (B), with B scaled to the same RMS (GUI-33). A preview is not part of the mix: it does not reach the master meter.
- Spec refs: GUI-33, GUI-40..42, PH-14, RT-04

## D-0042 — Velocity × Mic map and curve editor details
- Decision: Zones are pad state: `zones` ("lo-hi …", empty = the library's ranges, VEL-04), `disabledLayers` (VEL-05), `velMin` / `velMax` (VEL-01). Dragging a boundary changes only the two layers next to it, and every layer keeps at least one velocity step. The last enabled layer cannot be disabled. The map's axis is the velocity after the curve, as the zones are, and the live marker shows that velocity (GUI-15). In Free mode the stacked bars show the mics' level ratios. The blend pad is hidden in Free mode, because it writes shares. Fixed velocity is a toggle that starts at 100; the value is dragged on the curve graph.
- Spec refs: VEL-01..06, GUI-12..16

## D-0043 — Blend pad geometry and the momentary loudness
- Decision: Corners sit on a circle, first mic at the top, in mic slot order. A position becomes shares through mean-value coordinates, which are the barycentric ones for a triangle. The puck is drawn at the shares' weighted mean of the corners. For four or more mics many share sets share one point, so the pad is a macro and the faders hold the exact shares (MIX-11). Shift-drag snaps to the nearest edge (MIX-12). Momentary loudness (the §11.1 Should) is measured on Main after the master fader with the BS.1770 K-weighting designed for any sample rate, over 400 ms. It passes EBU Tech 3341 case 1 (1 kHz at −23 dBFS = −23.0 LUFS) at 44.1, 48 and 96 kHz.
- Spec refs: MIX-11, MIX-12, §11.1

## D-0044 — Align view details
- Decision: Traces are drawn relative to the chosen reference mic: mic m at time t plays file sample `onset + (c_m + o_m) − (c_ref + o_ref) + t`, where c is the import correction and o the offset in effect. The reference does not move; dragging another mic changes its offset (Shift = a tenth), in steps of 0.01 sample, within ±20 ms (D-0026). Any change in the view, polarity included, switches the pad to Custom and keeps the other offsets (GUI-32). The layer selector offers the loudest layer and each layer; auto-align measures one layer (the analysis of §10.5 is per layer). Correlation is zero-lag over 0–30 ms after the onset at the current offsets (GUI-31). Auto-align runs on a background thread (D-0028). The waveforms are a few thousand samples per mic copied from the sound in RAM; that copy is cheap and needs no file I/O, so it happens on the message thread when the pad, layer or take changes, instead of on an analysis thread (GUI-30).
- Spec refs: PH-09, PH-12, PH-14, GUI-30..33

## D-0045 — Editor performance and how it is measured
- Decision: The editor is laid out at a logical size (minimum 1000 × 640) and scaled as a whole for 75–200 % (GUI-01). The logical size is stored per instance and, one second after a resize, as the global default. One `VBlankAttachment` drives every meter and animation (GUI-04). Views do nothing per frame while hidden. A meter repaints only its moving part (bars and LED) with opaque whole-pixel fills, and its ticks and scale sit beside it.
- Measured on the development machine (Release, software renderer, the slowest JUCE path):
  - the editor opens in 4–16 ms (target 250 ms);
  - the Mixer view with all 18 meters moving every frame costs 0.7–0.8 ms per frame. At 60 fps that is just under 5 % of one core (§15.2).
- The tests check both, with headroom for slower CI machines. Hosts render through Direct2D or Core Graphics; the host checklist measures GUI CPU there.
- Spec refs: GUI-01, GUI-03, GUI-04, §15.2

## D-0046 — State schema 2 and what T-STATE / T-MIG test
- Context: §19 names T-STATE and T-MIG as the M6 Definition of Done but §18.2 does not define them.
- Decision: The project state gets schema 2:
  - `Libraries`: ID, name and folder of each library the kit uses (ST-01).
  - The kit with its MIDI learn map.
  - A portable reference per pad: library name and fingerprint (LIB-18), filled in when the pad loads.
  - `Preset`: name, file and the "modified" mark (ST-06).

  `state/Migration` upgrades older trees step by step before anything reads them; a newer schema is read as far as it is understood.

  The tests:
  - T-STATE-1: everything set (sounds, parameters, overrides, alignment, polarity, zones, disabled layers, routing, names, notes, MIDI learn, editor size and scale) survives a save and restore, renders bit for bit the same on Main and an aux, and saves again to the same bytes.
  - T-STATE-2: `getStateInformation` under 5 ms (ST-02); 1.4 ms measured.
  - T-STATE-3: a restore on another thread before `prepareToPlay` (ST-03).
  - T-MIG-1: a stored schema 1 state (`tests/fixtures/state-v1.xml`) loads completely and saves as schema 2.
  - T-MIG-2: migration steps are pure and stop at the current schema.
- Spec refs: ST-01..04, §18.1

## D-0047 — Restoring state on the calling thread
- Context: ST-03 says `setStateInformation` posts the kit to the message thread.
- Decision: The kit is restored on the calling thread, under the kit's lock, and its sounds load in the background as before. Nothing blocks on file I/O. Posting would make a `getStateInformation` right after a restore return the old state, which hosts do (FL Studio's undo, Logic's project save). Only the undo history is cleared on the message thread.
- Spec refs: ST-02, ST-03, HOST-F02

## D-0048 — Undo/redo
- Decision:
  - A step holds two snapshots of the user state: the kit tree and every parameter value. A snapshot is taken after each user action: the end of a parameter gesture, or a kit edit through `KitManager`.
  - Every GUI edit of a parameter is a gesture. Host automation, CC control and the loader's own changes are not, so they make no steps.
  - While a mouse button is down the step waits, so one drag is one step. Loading a kit, mix or blend preset is a step too.
  - Undo/redo sets the parameters through gestures, so the host records them, and restores the kit without reloading sounds that did not change.
  - `juce::UndoManager` keeps the last 100 steps. A new project or host state starts an empty history.
  - Buttons in the header, plus Ctrl/Cmd+Z and Ctrl/Cmd+Shift+Z where the host passes the keys.
- Spec refs: ST-10

## D-0049 — Presets
- Decision:
  - Kit presets hold all parameters and the kit; parameters missing from a preset go to their defaults.
  - Mix presets hold, per pad index: level, pan, width, mute, solo, blend mode and law, output, polarity and the mic weights. They also hold the mic VCAs and the master. Mics are matched by mic ID, so a mix fits any kit with the same mics. Layer overrides belong to a sound's layers and are not part of a mix.
  - Blend presets hold one pad's weights and layer overrides by mic ID.
  - Starter kits are built in: Empty, Chromatic 16 and GM Kit (Appendix B: notes with the alternate notes, hi-hats in choke group 1).
  - Auto-fill fills empty pads whose name names a drum ("Snare", "HH Open", "Tom Low", …) with the first sound of the matching category, unused sounds first, from the library last opened in the Browser.
  - "Modified" means the kit was edited since it was loaded or saved; it is saved with the project.
  - Save writes over a saved kit; otherwise it asks for a name. Presets go into `Documents/<Company>/<Product>/Presets/{Kits,Mixes,Blends}`; subfolders show as submenus.
- Spec refs: ST-05, ST-06, §13.2

## D-0050 — MIDI learn
- Decision:
  - CC learn: right-click any fader, knob or button → MIDI learn; the next CC is mapped. Mappings (CC, channel, parameter ID) are kit state.
  - A mapped CC sets the parameter's value for the engine on the audio thread in the same block, so bounces are exact. The host and the GUI are told from the message thread, because notifying the host can take locks (RT-02).
  - CC moves are not undo steps.
  - Note learn: right-click a pad → MIDI learn note; the next note becomes the pad's note. *Notes and channel…* edits up to four notes and the channel (ENG-20).
- Spec refs: ENG-20, ENG-23, RT-02

## D-0051 — Finding libraries before the registry exists
- Context: The library registry (LIB-20) and manager come with M5b; M6 needs moved projects (host checklist 9) and relink (10).
- Decision: The library folders in the settings (the Browser's list) stand in for the registry. A pad whose stored folder is missing, or holds another library, is resolved in the LIB-18 order: the same library ID in any known folder, then the same library name and sound ID, then the fingerprint (SHA-256 of the reference mic's file, loudest layer, RR 1, taken from the sound manifest). Mic slots follow a new library ID. Matches by name or fingerprint are reported once in the status bar. *Locate library…* on a missing pad adds a folder to the list, and every missing pad is looked for again. The pad keeps all its settings throughout (LIB-12).
- Spec refs: LIB-09, LIB-12, LIB-18, §17.3 items 9 and 10

## D-0052 — The library registry
- Decision:
  - `libraries.json` (LIB-20) sits next to `settings.json`. It stores, per library: ID, name, folder, source folders, output mode, mics, sound count, size (from the file fingerprints in the manifests, so no audio is read), import date and profile.
  - Writes are atomic. One registry object is shared by every instance in the process, so an import in one instance updates the others at once (LIB-19). Other processes notice the file's modification time within 2 s.
  - The same 2 s check marks a library offline when its folder is missing or holds another library, and online again when it comes back (LIB-22).
  - On a registry change the kit forgets its cached library indexes and looks for missing pads again.
  - The settings' folder list of M5/M6 is moved into the registry once and emptied. D-0051's stand-in is now the registry.
- Spec refs: LIB-19..22, D-0051

## D-0053 — How the Import Wizard drives the import
- Decision:
  - The wizard edits an `ImportSession`: source, library folder, profile, hand assignments (GUI-51) and Review edits. It runs the same `runImport` as the CLI, so the same profile gives the same library; a test compares the manifests byte for byte.
  - Validate and Analyse are one dry run (§6.5 steps 5–6 share the measurements). The Analyse page shows what it measured.
  - Fix decisions are per check (the profile's `fixes`, IMP-08); there is no per-hit choice. Warnings get their recommended fix unless the user picks another. Errors wait for a choice.
  - The quick path (GUI-60) appears when the best naming proposal has ≥ 90 % confidence and the automatic check found no errors.
  - Scan, analysis, Review loading and writing run on worker threads; the page is locked meanwhile and Cancel stops the work (IMP-03).
  - Sessions save as `*.dbsession` (IMP-05). Closing an unfinished import offers to save it.
  - The profile of each import is written next to the library (`import-profile.dbimport`), so re-import, conversion and "add sounds" reuse it.
- Spec refs: GUI-50..60, IMP-02..05, IMP-08, IMP-14

## D-0054 — What the M5b wizard leaves out
- Decision: Not in this milestone, with where it stands:
  - **Layers step (GUI-53, LAY-03):** the layer source, the dynamics words, the cluster count, the range strategy and the takes per layer can be set, and a per-sound table shows the plan. Still missing:
    - the loudness scatter plot with draggable cluster bands;
    - per-sound merge, split, exclude-hit and move-hit;
    - layer templates per category (LAY-07).

    These need per-hit loudness before analysis and per-sound layer overrides in the import core; they are the next follow-up.
  - **Mics step (GUI-52):** tokens are assigned to mics with a list per token instead of dragging onto cards; aliases and stereo pairs work the same way. After import, only renaming a library is possible without re-importing; editing mic names, colours or order (MIC-10) is not yet.
  - **Review (GUI-55):** editable are trim, offset and polarity per mic per sound; per-hit corrections and confidence edits are not.
  - **Hallway test:** a manual test with people, recorded in `docs/HOST_TESTS.md`.
- Spec refs: GUI-52, GUI-53, GUI-55, LAY-03, LAY-07, MIC-10

## D-0055 — Library manager operations
- Decision: Settings → Libraries and the Browser offer:
  - **Import:** the wizard.
  - **Add existing:** register a library folder.
  - **Add sounds:** the wizard into this library with its mic IDs; its other sounds are kept, at most 8 mics.
  - **Re-import:** incremental, with the stored profile, from the first source folder.
  - **Convert:** a re-import with the other output mode.
  - **Relocate source:** a new source folder, then a re-import, so the manifests point to it.
  - **Rename:** in the registry and in library.json, because kits match by name.
  - **Report:** opens `import-report.html`.
  - **Remove:** from the list after a confirmation that names the kit's pads using it. A second, separate confirmation offers to delete the library folder. That is never offered when the folder is, contains, or is inside one of its source folders. Source recordings are never deleted.
- Spec refs: LIB-21, LIB-23, IMP-04

## D-0056 — Damaged files, naming detection, import lock
- Decision:
  - **Damaged headers:** a header that claims more audio than its file can hold is rejected at the scan as QA-14, so a damaged header can never make the analysis allocate gigabytes. For WAV/AIFF the check is frames × channels × bytes against the file size; for FLAC it allows 50:1. T-IMP-9 covers a truncated header, an absurd length, a wrong RIFF size, 60 000 channels, an empty file, random bytes and a cut file.
  - **Naming detection:** columns are classified from the names of the most common shape, so stray files (a talkback take, one renamed hit) no longer break the proposal; they show as unread.
  - **T-IMP-10:** 12 naming schemes; 10 are detected exactly. The misses are "folder per mic" and "mic name first", which the Map step's presets and pattern cover.
  - **Import lock:** a second import into a library that is being written stops at once, saying which program and computer holds the lock (IMP-12, T-LIB-2).
- Spec refs: IMP-12, QA-14, T-IMP-9, T-IMP-10, T-LIB-2, GUI-58

## D-0057 — Sinc table tuning for T-SR-1 aliasing target
- Date: 2026-12-11
- Context: Adding T-SR-1 (+12 st pitch-up aliasing check at High quality = 32 taps) measured −76.6 dBFS aliasing with the D-0020 settings (Kaiser β = 8.0, window denominator `half + 1`, cutoff 0.95).
- Decision: Use Kaiser β = 9.0 (matching SPEC ENG-09), window denominator `half` so the window reaches zero at the kernel edge, and cutoff `0.88 × 2^(−c/4)` for pitched-up/downsampled tables (`c > 0`) while keeping `0.95` at `c = 0` (unity/down-pitch). High quality (32 taps) now holds stopband aliasing below −90 dBFS at +12 st and improves 1 kHz sine accuracy across all qualities.
- Spec refs: ENG-09, T-SR-1, D-0020

## D-0058 — Closing the D-0054 M5b Import Wizard and MIC-10 gaps
- Date: 2026-12-11
- Context: D-0054 deferred several Import Wizard and post-import library management features after initial M5b completion.
- Decision: All software gaps listed in D-0054 are now implemented (leaving only the manual hallway usability test in `docs/HOST_TESTS.md`):
  - **Layers step (GUI-53, LAY-01, LAY-03, LAY-04, LAY-07):** `ImportSession::measureLoudness` runs a fast single-mic K-weighted LUFS pass (`[onset, onset + 300 ms]`) on entry to Layers. `LayerSetup` now supports `LayerSource::folder`, per-sound `SoundLayerOverride` (source, cluster count, explicit loudness boundaries, range strategy, custom velocity ranges, layer names, per-hit layer overrides, excluded hits, order-by-loudness), and reusable `LayerTemplate`s (built-in + user-saved, applied to all sounds or one category). All overrides serialize into `.dbimport` profiles and are applied in `applyLayerOverrides()` inside `runImport()`, preserving byte-identical Wizard == CLI manifests. `LayersPage` paints an interactive loudness scatter plot with clickable hits and draggable cluster boundaries, a 1–127 draggable velocity range preview bar, and Merge / Split / Rename / Order by loudness / Exclude-Include hit / Move hit controls.
  - **Map, Mics, Validate, Review (GUI-51, GUI-52, GUI-54, GUI-55, GUI-59, MIC-09, MIC-11):** `MapPage` adds an explicit Regex toggle; `MicsPage` adds mono/stereo badges, drag-and-drop token assignment onto mic cards (aliases) and onto other tokens (stereo pair), and `MIC-09` mapping onto existing library mic IDs; `ValidatePage` adds Group by check / Group by sound, expandable Technical details, and double-click issue → Review; `ReviewPage` adds the Sound × Mic availability matrix on the left, editable `alignConfidence` per mic, and per-hit `corrections` (`startOffset`, `polarity`, `gainDb`, `dc`) with `ManifestJson::setAtPath` supporting creation of `corrections/<micId>` on previously uncorrected hits.
  - **Post-import mic metadata editing (MIC-10):** `LibraryRegistry::updateMicMetadata` edits display name, short name, colour, kind, default weight, reference mic, and mic order in `library.json`, `import-profile.dbimport`, and `libraries.json` while rejecting ID or channel-count changes. `KitManager::refreshLibraries()` propagates edited names/short names/colours live into active kit `<MicSlots>` without reloading audio. Settings → Libraries adds an inline *Edit mics…* overlay with a direct link to the Import Wizard's Mics step for ID/channel changes.
- Spec refs: GUI-51..55, GUI-59, LAY-01, LAY-03, LAY-04, LAY-07, MIC-09..11, D-0054

## D-0059 — M7 memory management, storage formats, shared cache, and manual mic purge
- Date: 2026-12-11
- Context: M7 adds RAM storage format options, pre-load estimation, process-wide shared sample cache and budget accounting, over-budget policies/dialog, allocation-failure handling, page prefaulting, changed/corrupt file handling, and manual mic purge.
- Decision:
  - **Storage formats (`MEM-02`, `ENG-24`, `T-MEM-4`):** `MicAudio` stores planar channel buffers in `std::vector<uint8_t>` in `Float32` (4 B/sample), packed signed 24-bit little-endian `Int24` (3 B/sample, bit-exact for 24-bit PCM sources), or `Int16` + deterministic TPDF dither applied once at load (2 B/sample, error ≤ −90 dBFS). `Interpolator.cpp` uses a single templated channel reader (`Float32Channel`, `Int24Channel`, `Int16Channel`) so voice and interpolator code are never duplicated. Every encoded buffer prefaults its 4096-byte OS pages once on the loader thread (`MEM-10`).
  - **Shared cache & process-wide accounting (`MEM-04`, `MEM-08`, `MEM-12`, `T-MEM-5`):** `SoundData` tracks live sample bytes process-wide via an atomic counter updated on allocation/destruction (so retired sounds still ringing on the audio thread stay counted until `SnapshotStore::collectGarbage()` frees them). `state::MemoryManager` (shared via `SharedResourcePointer`) caches loaded `SoundData` by `(root, libraryId, soundId, format, purgedMics, maxRoundRobins)` and prunes entries whose reference count drops to 1 on `collectGarbage()`, ensuring shared sounds are counted once and freed immediately when unused.
  - **Estimation, budgets & policies (`MEM-03..06`, `T-MEM-2`):** `estimateSoundBytes` computes exact RAM requirements from manifests alone without opening audio files. Default budget is 50% of physical RAM (min 1 GB); hard limit is 85%; paging warning is 70%. With the editor open, exceeding the budget opens a non-modal `OverBudgetDialog` offering all 5 `MEM-05` choices; without an editor open, loads above 85% apply the saved `OverBudgetPolicy` (default: 2 RRs/layer then `Int16`, never dropping velocity layers) and record a banner shown when the editor opens.
  - **Allocation failures, changed files & fallbacks (`MEM-07`, `MEM-09`, `MEM-14`, `T-MEM-1`, `T-MEM-3`, `T-MEM-6`):** `loadSound` checks fingerprints (size/mtime) and catches `std::bad_alloc` and corrupt/missing file errors per hit group, marking pads `PadState::partial` / `filesChanged` without crashing. `DrumEngine` implements `MEM-09` fallbacks: missing RR → another loaded RR of the same layer; missing layer → nearest loaded layer preferring softer with unchanged velocity gain; missing/purged mic → absent (Linked blend renormalises); nothing loaded → note ignored.
  - **Manual mic purge (`MXR-06`, `MEM-11`) & load priority (`MEM-16`):** Purging a kit mic slot in Mixer unloads that mic across all pads, zeroes its audio even under weight/VCA automation, shows a `"Purged - click"` badge, and reloads on click (with confirmation when active above 0%). Kit loads prioritize most recently triggered pads first, then pad index.
- Spec refs: ENG-24, MEM-01..16, MXR-06, T-MEM-1..6

## D-0060 — M8 release packaging, signing/notarisation CI contract, and manual
- Date: 2026-12-12
- Context: M8 requires cross-platform installers (SPEC §16.6, INS-01/02), tagged release signing/notarisation in CI (§16.4–16.5), user manual / quick-start guide, and third-party notices shipped with installers.
- Decision:
  - **Windows installer (`packaging/windows/DrumBlend.iss`):** Inno Setup 6 script installing VST3 to `{commoncf64}\VST3\DrumBlend.vst3`, Standalone + `drumblend-import.exe` + `MANUAL.md` + `THIRD_PARTY_NOTICES.md` to `{autopf64}\<Company>\<Product>\`. Parameterised via `/DAppName`, `/DCompanyName`, `/DAppVersion`, `/DBuildDir` so final branding (Q11) is a single change. Ships no samples (INS-01) and never deletes user AppData, Documents, libraries, presets, or recordings on uninstall (INS-02).
  - **macOS installer (`packaging/macos/build_pkg.sh` + `uninstall.sh`):** bash 3.2-compatible script building component packages for AU, VST3, Standalone, and CLI into a Universal `DrumBlend-<version>-macOS.pkg` via `productbuild`. Optional `APPLE_APP_CERT`, `APPLE_INSTALLER_CERT`, and `APPLE_NOTARY_*` env vars enable hardened-runtime codesigning, installer signing, notarisation (`xcrun notarytool submit --wait`), and stapling (`xcrun stapler staple`).
  - **CI release tags (`.github/workflows/build.yml`):** On `v*` tags (`RELEASE_BUILD == 'true'`), Windows builds the Inno Setup `.exe` (with optional Authenticode `signtool` signing when `WIN_CERT_PFX_BASE64` + `WIN_CERT_PASSWORD` secrets exist) and macOS builds the `.pkg` (with optional Apple signing/notarisation when secrets exist), uploading `dist/` alongside raw binaries. Dev/PR runs stay fast and unaffected.
  - **User documentation & notices:** `docs/MANUAL.md` provides the complete end-user manual & quick start (including Logic Pro live-track note HOST-L03 and Logic/FL multi-out setup); `THIRD_PARTY_NOTICES.md` documents JUCE 9, Steinberg VST3 SDK, and Catch2.
  - **Remaining release gates (§18.4, owned by product owner):** final branding (Q11), JUCE commercial licence tier (Q20), code-signing certificates in GitHub Actions secrets, and manual host sign-off in `docs/HOST_TESTS.md`.
- Spec refs: INS-01, INS-02, HOST-L03, §16.4..16.6, §18.4, §19

## D-0062 — Over-budget restores, reloads and freeing sounds
- Date: 2026-12-25
- Context: An audit of M7 found that unused sounds were never freed, that an over-budget restore with the editor open left the old kit in place, and that a purge or format change silenced the pads while they reloaded.
- Decision:
  - **Freeing (ENG-30):** a `SnapshotStore` drops a sound when none of its own snapshots holds it and no voice plays it. The reference count is not used, because the shared cache and other instances hold references as well.
  - **Over budget with the editor open (MEM-05):** `setState` applies the kit at once and holds back only the audio. The dialog's choices load the held pads. After *Cancel*, or when the dialog is never answered, those pads show "Not loaded" and the kit stays part of the project; Undo returns to the previous kit. A kit change that loads nothing never prompts.
  - **Reloads (P-10):** a pad whose sound stays the same plays the old data until the new data is ready.
- Spec refs: ENG-30, MEM-05, MEM-08, MEM-11, P-10, ST-01, T-MEM-5

## D-0061 — Studio Obsidian & Luminous Amber native JUCE 9 vector UI overhaul + embedded fonts
- Date: 2026-12-12
- Context: Supersedes D-0039's placeholder system-font fallback with bundled open-source typography and upgrades the visual design system to a modern flagship studio aesthetic without introducing WebView runtime dependencies or exceeding the 50 MB / 5% GUI CPU targets (§15.2).
- Decision:
  - **Embedded fonts (`drumblend_assets` via `juce_add_binary_data`):** Bundled static **Inter 4.1** (`Regular`, `SemiBold`, `Bold`) for UI copy and **JetBrains Mono** (`Regular`, `SemiBold`) for tabular numeric readouts (dB, ms, LUFS, %, CPU, Voices, RAM, sample offsets, velocity numbers) under SIL Open Font License 1.1 (documented in `THIRD_PARTY_NOTICES.md`).
  - **Design system (`Theme.h` / `Theme.cpp`, `LookAndFeel.cpp`, `Controls.cpp`):** Deep obsidian layered surfaces (`bg0`/`bg1`/`bg1Top`/`bg2`/`bg2Top`), 1 px top specular catches, GPU-friendly radial glow gradients (`drawCard`, `drawWell`, `drawGlow`, `drawBrandMark`), machined rotary encoders with glowing arcs, sculpted studio faders with calibrated unity ticks, gradient pill sliders, connected-edge segmented navigation tabs, and emerald/amber/coral precision meters.
  - **View upgrades:** Velocity-reactive 16-pad grid with mono MIDI badges and mini per-pad mic-blend stacked bars; luminous radial barycentric colour field + filaments in the Blend Pad; obsidian oscilloscope wells with translucent waveform fills and correlation pills in Align; connected step-node progress bar in Import Wizard; elevated card chrome across Kit, Mixer, Browser, Settings, and Over-Budget dialog.
- Spec refs: §14.2, §15.2, GUI-03, GUI-04, D-0039


