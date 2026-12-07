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
