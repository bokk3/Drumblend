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
