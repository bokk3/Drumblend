# Importing recordings

How DrumBlend turns a folder of multi-mic drum recordings into a library. The behaviour is specified in `SPEC.md` §6.5–6.13; this guide explains it in practice. The Import Wizard in the plug-in and the command-line tool `drumblend-import` run the same code: the same profile gives the same library.

## In the plug-in: the Import Wizard

Open it from the Browser (*Import…*), from the empty Kit view, from Settings → Libraries, or by dropping a folder onto the plug-in window. The steps:

| Step | You do |
|---|---|
| Source | Choose the folder. The naming is detected; if it is recognised and nothing needs a decision, *Import with recommended settings* does everything in one go. A saved session or profile can be loaded here |
| Map | Check how each file name is read; fix the pattern (with an explicit *Regex* toggle for `re:` mode), or select files and *Assign* them by hand |
| Mics | Which file names are which microphone (drag tokens onto mic cards for aliases or onto another token for an L/R stereo pair; mono/stereo badges), names, colours, kind, default blend, reference mic, order. *Same mics as* maps onto a previously imported library's mic IDs |
| Layers | Pre-analysis loudness scatter plot with draggable cluster boundaries, velocity layers from names, sub-folders or loudness, reusable layer templates (all sounds or per category), 1–127 draggable velocity range bar, and per-sound Merge / Split / Rename / Order by loudness / Exclude hit / Move hit |
| Validate | The checks in plain language, grouped *By check* or *By sound*, with expandable *Technical details* and double-click to jump to Review. Errors need a choice; warnings get the recommended fix unless you pick another |
| Analyse | What was measured per sound and mic |
| Review | Sound × Mic availability matrix on the left; listen per take and mic, see the mics overlaid, and edit per-mic trim / timing / polarity / confidence as well as per-hit take corrections |
| Write | In place or copied into the library folder, the folder, sample rate for copies (with 48 kHz tip for 96/192 kHz sources), disk and RAM estimates, *Save profile*, *Start* |

Closing an unfinished import offers to save the session to continue later. Finished libraries appear in the Browser of every open instance. Settings → Libraries manages them (add sounds, re-import, convert, relocate the recordings, *Edit mics…* without re-importing, rename, report, remove).

## What you need

- One audio file per **microphone** per **hit**: WAV, AIFF or FLAC, mono or stereo, 44.1–192 kHz. Lossy formats (MP3, Ogg, AAC, …) are listed as not imported.
- File and/or folder names that say which **sound**, **mic**, **velocity layer** and **round robin** a file is. Layers and round robins may also be inferred (see below).
- All mics of a hit recorded at the same moment. The import checks this.

Source files are **never modified**. Repairs are stored as metadata in the library. Audio is only rewritten when you choose *consolidate*, and then only into the library folder.

## The pipeline

```
Source    scan folders, read file headers only
Map       naming pattern -> sound / mic / layer / round robin per file
Mics      which file names are which microphone
Layers    velocity layers and round robins
Validate  18 checks (QA-01..QA-18); errors wait for a decision, warnings get their recommended fix
Analyse   onsets, level trims, mic timing + polarity, correlation, loudness, velocity ranges
Write     manifests (+ optional consolidated audio), atomically; HTML/CSV report
```

The CLI commands map onto this:

| Command | Does |
|---|---|
| `detect <src> [--write-profile p.dbimport]` | Proposes naming patterns and a mic setup; optionally saves them as a profile to edit |
| `validate <src> [options]` | Everything up to Analyse; writes nothing (except `--report`) |
| `import <src> --out <library> [options]` | The full pipeline |
| `demo <folder> [--break <name>] [--rate <hz>]` | Writes a synthetic multi-mic library to experiment with |

Exit codes: `0` ok, `1` unresolved issues, `2` usage error, `3` failure.

## Naming patterns (Map)

A pattern is matched against each file's path **relative to the source folder**, with `/` separators and without extension.

| Token | Meaning |
|---|---|
| `{sound}` | The drum sound (required) |
| `{mic}` | The microphone (required) |
| `{layer}` | Velocity layer: `v01`, `03`, `pp`…`ff`, `soft`/`hard`, or `vel100` (a MIDI velocity) |
| `{rr}` | Round robin / take number |
| `{category}` | Kick, Snare, … (otherwise guessed from names) |
| `{ignore}` or `*` | Anything within one path segment |

Examples:

| Files | Pattern |
|---|---|
| `Snare/SN_Brass/SN_Brass__cond__v03__rr02.wav` | `{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}` |
| `Kick01_SM57_ff_3.wav` | `{sound}_{mic:SM57\|C414\|R121}_{layer:pp\|mf\|ff}_{rr:\d+}` |
| `Toms/Floor/OH/Floor-hard-02.wav` | `{category}/{ignore}/{mic}/{sound}-{layer}-{rr}` |

- A token may carry its own regular expression after `:`. This is how underscores inside sound names stay unambiguous: `{mic:OH_L|OH_R}`.
- A token used twice (e.g. `{sound}` as folder and in the name) must have the same value in both places.
- `re:` starts a raw regular expression with named groups: `re:(?<sound>[^_]+)_(?<mic>[^_]+)_(?<layer>\w+)`.
- Matching is case-insensitive unless the profile sets `"caseSensitive": true`.

**Auto-detection.** Without a pattern, `detect` (and `import`/`validate`) split the names by the most common delimiter (`__`, `_`, `-`, space, `.`) and classify the columns from the right. Columns are recognised as mic names (known words like `cond`, `ribbon`, `SM57`, `OH`, `room`, or a small balanced set), dynamics, numbered layers (`v01`, `vel100`) and round robins (`rr02`, `take3`, plain numbers). Folders become mic, layer, sound or category folders. Every proposal is verified against all files and gets a confidence: the share of files matched × completeness of the hit groups.

Files that don't match are reported as **QA-16** and left out.

## Microphones (Mics)

Every distinct `{mic}` value is a candidate. The suggested setup:

- **Names and kinds** from known words: `cond`/`condenser` → Condenser, `rib`/`ribbon` → Ribbon, `dyn`/`dynamic` → Dynamic, `oh`/`overhead` → Overheads (overhead), `room`/`amb`/`far` → Room (room). Model names (`C414`, `SM57`, `R121`, …) keep the model as name.
- **Aliases:** tokens with the same meaning become one mic (`cond` + `Condenser`). Add more by listing several `tokens`.
- **Stereo from split files:** `OH_L` + `OH_R` (also `L`/`R`, `Left`/`Right` suffixes) become one stereo mic.
- **Reference mic:** `"auto"` picks the mic that hears the hits first (smallest median delay), preferring close mics. All alignment values are relative to it.
- **Limits:** at most 8 included mics; exclude the rest with `"include": false`.
- The first mic gets default weight 100 %, the others 0 %.

A sound may lack a mic that the library has (e.g. no room mic on one sound).

## Velocity layers and round robins (Layers)

| `layers.source` | When |
|---|---|
| `token` (default) | The names contain a layer: numbers, dynamics (`dynamicNames` table, editable) or `vel` values |
| `folder` | Sub-folder names define the velocity layers (without needing a `{layer}` token in the file name) |
| `loudness` | No layer in the names: all hits of a sound are measured and clustered by loudness. `clusterCount` 0 = automatic (splits at gaps ≥ 2 dB that are also ≥ 3× the median gap), or explicit `loudnessBoundaries` per sound |

- Per-sound layer overrides (`layers.soundOverrides`) and reusable templates (`layers.templates`) are stored in `.dbimport` profiles and applied identically by both the Import Wizard and the CLI.

- Layers are always ordered by **measured** loudness. If the names disagree, QA-04 offers to reorder.
- **Round robins** come from `{rr}`. Without it, the k-th file of each mic (natural sort order) belongs to hit k.
- At most 32 layers per sound and 16 round robins per layer (`maxRoundRobins`). Extra hits keep the ones closest to the layer's median loudness.
- **Velocity ranges** (`rangeStrategy`): `loudness` (default; proportional to the measured steps), `equal`, `token` (velocity in the name = top of the layer), or `custom` (`customRanges`). Ranges always cover 1–127 without gaps. Pads can still edit their own zones later.

## Checks and fixes (Validate)

Errors block the import until you decide. Warnings get their recommended fix automatically (`applyRecommended: "warnings"`, the default). `"all"` also applies recommended fixes to errors; `"none"` applies nothing. An explicit choice per check (`"fixes"` in the profile, or `--fix QA-xx=action`) always wins.

| Check | Level | Finds | Actions (recommended first) |
|---|---|---|---|
| QA-01 | error | Mic files of one hit have different lengths | `pad`, `exclude` |
| QA-02 | error / warning | Mic timing varies between hits (files cut one by one) | `resync`, `exclude`, `accept`; without a majority group: `onset-align`, `resync`, `exclude`, `accept` |
| QA-03 | error | A mic is inverted on some hits only | `correct`, `exclude` |
| QA-04 | warning | Levels normalised per file, mic ratios changing per layer, or layers out of order | `reorder` / `accept`, `restore-step` |
| QA-05 | error | Different sample rate in the library, or different channel count for one mic | `convert` (consolidate only), `exclude` |
| QA-06 | warning | Clipping | `accept`, `exclude` |
| QA-07 | warning | DC offset (measured in the pre-roll or quiet end) | `subtract`, `accept` |
| QA-08 | warning | Attack cut off, or more than 20 ms silence before the hit | `accept` / `trim`, `exclude` |
| QA-09 | warning | Still ringing in the last 10 ms | `fade`, `accept` |
| QA-10 | error | A hit lacks a mic the other hits have | `absent`, `exclude` |
| QA-11 | warning | Natural mic timing lost (every file trimmed to its own transient) | `acknowledge` |
| QA-12 | warning | Silent mic file | `absent`, `exclude` |
| QA-13 | warning | Duplicate audio under two names | `keep-first`, `accept` |
| QA-14 | error | Damaged, empty or unsupported file | `exclude` |
| QA-15 | warning | Shorter than 10 ms or longer than 60 s | `accept`, `exclude` |
| QA-16 | warning | Name not recognised, unknown mic, conflicting or lossy file | `ignore` |
| QA-17 | warning | Name not portable (reserved names, non-ASCII, `?`, long paths) | `acknowledge` |
| QA-18 | warning | Mic timing falls into separate groups (mics moved between takes) | `keep-majority`, `accept` |

What the fixes write (all phase-safe: no per-mic filtering, ever):

| Fix | Effect |
|---|---|
| `resync` | Per hit and mic, a start offset that restores the sound's median mic timing |
| `onset-align` | Per hit, offsets that align every mic's transient with the reference. *As recorded* becomes unavailable for that sound |
| `correct` | Per-hit polarity flip back to the majority |
| `subtract` | Constant DC value removed at load |
| `trim` | Pre-roll trimmed to 1 ms, equally for every mic of the hit |
| `fade` | 5 ms end fade, equally for every mic of the hit |
| `pad` | Shorter files are treated as ending in silence (physically padded when consolidating) |
| `absent` / `keep-first` | That mic is not used for that hit; the blend renormalises over the others |
| `exclude` | The hit (or file) is left out |
| `restore-step` | Per-layer gains restore a level step (`restoreLayerStepDb`, default 6 dB) |

Every issue, its action and who chose it (`auto`, `profile`) is in the report.

Thresholds are configurable under `"thresholds"` in the profile. The defaults are in `source/import/ImportProfile.h`.

## Calibration (Analyse)

Per sound:

- **Onset** of each hit on the reference mic (−30 dB below peak, back to the previous zero crossing).
- **Trim** per mic: K-weighted loudness (ITU-R BS.1770) of the loudest layer, matched to the reference mic (±18 dB max).
- **Alignment and polarity** per mic: cross-correlation of the 80 Hz–5 kHz band in the first 34 ms. Sub-sample precision comes from a symmetric, tapered refinement step. The search range is ±5 ms (±20 ms for room mics). Stereo mics are measured per channel. If the median confidence is below 0.3, the offset is not applied.
- **Correlation matrix** per layer (K-weighted, aligned, polarity-corrected), used later for loudness-neutral mic blending.
- **Inter-layer step** and velocity ranges.

Accuracy on the synthetic test library: pure delays within 0.02 sample, per-hit mic timing within 0.1 sample (≈ 2 µs at 48 kHz; see DECISIONS D-0012).

## Output (Write)

| `output.mode` | Library folder holds | Use when |
|---|---|---|
| `reference` (default) | Manifests only; they point to the original files (absolute paths) | Recordings stay where they are |
| `consolidate` | Manifests + converted copies in `Sounds/<Category>/<id>/<id>__<mic>__vLL__rrRR.wav` | Sources are scattered, on a removable drive, or need conversion |

Consolidation writes 24-bit WAV (32-bit float for float sources) and optionally resamples to `output.sampleRate`. Resampling uses one zero-delay sinc filter for every file of a hit group, so mic timing and onsets don't move. Identical-channel stereo files become mono (`monoFromIdenticalStereo`). All sample-based metadata is scaled with the rate.

Library folder:

```
<library>/
  library.json         id, name, version, sample rate, reference mic, mics
  index.json           all sounds with their manifest paths
  import-report.html   every check, fix and calibration value
  import-report.csv    the issues as a table
  Sounds/<Category>/<sound-id>/sound.json   (+ audio when consolidated)
```

Writing is **transactional**: everything goes into a hidden `.<name>.importing-…` folder next to the library, which is swapped in at the end. A crash never leaves a half-written library. The next import (or `recoverInterruptedWrite`) restores or cleans up. A system-wide lock prevents two imports into the same library at once. Free disk space is checked first.

**Determinism.** The same sources and profile give byte-identical manifests. A fresh library's ID is derived from its name and source files, so the same recordings get the same ID on another machine.

## Re-importing

Importing into an existing library is **incremental** by default. A sound whose source files all have the same size and modification time is reused as it is. Changed and new sounds are analysed again. The library keeps its ID, and its `version` goes up. User adjustments stored in a sound's `"overrides"` (e.g. `"calibration/ribbon/trimDb": 9.5`) are re-applied after re-analysis. `--full` re-analyses everything.

## Profiles

A profile (`.dbimport`, JSON) stores every choice, so the next recording session with the same setup imports identically. `detect --write-profile` writes a starting point:

```json
{
  "schema": 1,
  "libraryName": "Session A",
  "pattern": "{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}",
  "caseSensitive": false,
  "mics": [
    { "id": "cond", "name": "Condenser", "short": "CND", "colour": "#4FC3F7", "kind": "close",
      "defaultWeight": 1.0, "include": true, "tokens": ["cond", "C414"] },
    { "id": "oh", "name": "Overheads", "short": "OH", "colour": "#FFB74D", "kind": "overhead",
      "defaultWeight": 0.0, "include": true, "tokens": [], "leftToken": "OH_L", "rightToken": "OH_R" }
  ],
  "referenceMic": "auto",
  "layers": { "source": "token", "dynamicNames": { "pp": 2, "mf": 5, "ff": 7 }, "clusterCount": 0,
              "rangeStrategy": "loudness", "customRanges": [], "maxRoundRobins": 16 },
  "thresholds": { "maxLagMs": 5.0, "maxLagRoomMs": 20.0, "lagWarnMs": 0.05, "lagErrorMs": 0.25 },
  "fixes": { "QA-02": "resync", "QA-01": "pad" },
  "applyRecommended": "warnings",
  "restoreLayerStepDb": 6.0,
  "output": { "mode": "reference", "sampleRate": 0.0, "monoFromIdenticalStereo": true }
}
```

Missing fields take their defaults. Command-line options (`--pattern`, `--name`, `--layers`, `--mode`, `--sample-rate`, `--fix`, `--apply-recommended`) override the profile. `--strict` fails on any issue and writes nothing (for automated checks).

## Trying it out

`demo` writes a synthetic library: two sounds × 3 layers × 3 round robins × 3 mics (condenser, ribbon 0.42 ms later, dynamic 0.10 ms later). The hits are rendered in continuous time, so the true delays are exact. `--break <name>` adds one editing mistake that a specific check must catch:

| `--break` | Check | `--break` | Check |
|---|---|---|---|
| `individually-trimmed` | QA-01 + QA-02 | `missing-mic` | QA-10 |
| `polarity-flip` | QA-03 | `trimmed-to-transient` | QA-11 |
| `normalised` | QA-04 | `silent` | QA-12 |
| `mixed-rates` | QA-05 | `duplicate` | QA-13 |
| `clipping` | QA-06 | `corrupt` | QA-14 |
| `dc-offset` | QA-07 | `too-short` | QA-15 |
| `truncated`, `long-preroll` | QA-08 | `unparsed-name` | QA-16 |
| `cut-tail` | QA-09 | `bad-name` | QA-17 |
| | | `moved-mics` | QA-18 |

```
drumblend-import demo broken --break individually-trimmed
drumblend-import validate broken                         # QA-01 + QA-02 need a decision
drumblend-import import broken --out fixed --fix QA-02=resync --fix QA-01=pad
```
