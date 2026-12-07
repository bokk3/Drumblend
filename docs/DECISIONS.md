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
- Decision: With `x` = 0 (hard left) … 1 (hard right): −3 dB = cos/sin of `x·π/2` (constant power); −6 dB = `1−x` / `x`; −4.5 dB = the geometric mean of those two; 0 dB = the sine/cosine balance curve (1 on the near side, cos on the far side). Hard left is always exactly (1, 0). The law is a per-machine setting (§13.4), default −3 dB; until the settings file exists (M6) it is an engine setting (`DrumEngine::setPanLaw`) that is not saved. The render tests use 0 dB, as T-NULL-1 prescribes.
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
- Purge (MXR-06) unloads sample memory and comes with memory management (M7, where §19 lists it). Exclusive solo on Alt-click (MXR-08), the meter drawing and the routing warning icon are GUI (M5); the M4 debug window shows meters and the fallback as text. Momentary LUFS on the master is a Should and comes with the M5 mixer view if time allows. Saving the pan law comes with the settings file (M6).
- Spec refs: MXR-06, MXR-08, §11.1, §13.4
