#pragma once

#include <juce_core/juce_core.h>

// Every user-visible string of the editor, in one place for later localisation (SPEC §0 rule 9, Q19). Strings with
// non-ASCII characters are juce::Strings decoded from UTF-8.
namespace drumblend::strings
{
// Header and status bar
inline constexpr const char* viewKit = "KIT";
inline constexpr const char* viewMixer = "MIXER";
inline constexpr const char* viewAlign = "ALIGN";
inline constexpr const char* viewBrowser = "BROWSER";
inline constexpr const char* settingsButton = "Settings";
inline constexpr const char* tipViewKit = "Kit view: pads, velocity layers and the mic blend of the selected pad";
inline constexpr const char* tipViewMixer = "Mixer view: pad channels, mic faders and the master";
inline constexpr const char* tipViewAlign = "Align view: timing and polarity of the selected pad's mics";
inline constexpr const char* tipViewBrowser = "Browser: find sounds in your libraries and load them onto pads";
inline constexpr const char* tipSettings = "Settings: libraries, sound quality, display";
inline constexpr const char* tipCpu = "Audio processing load of this plug-in instance";
inline constexpr const char* tipVoices = "Voices playing now / voice limit";
inline constexpr const char* tipRam = "Sample memory used by the sounds on the pads";
inline constexpr const char* tipMasterMeter = "Master output level";
inline constexpr const char* statusLibraryOk = "Library OK";
inline constexpr const char* statusNoLibrary = "No library";
inline constexpr const char* statusLoading = "Loading";
inline constexpr const char* statusWarnings = "Warnings";
inline constexpr const char* statusMidi = "MIDI";
inline constexpr const char* tipMidiActivity = "Lights up when a note plays";

// Kit view
inline constexpr const char* padsTitle = "PADS";
inline const juce::String padHint =
    juce::String::fromUTF8 ("click = audition (higher = louder) \xc2\xb7 drag sounds here from the Browser \xc2\xb7 "
                            "right-click for more");
inline constexpr const char* tipPad = "Click to play (the higher you click, the louder). Right-click: rename, colour, "
                                      "copy, paste, clear. Arrow keys move the selection.";
inline constexpr const char* padEmpty = "empty";
inline constexpr const char* padLoading = "loading";
inline constexpr const char* padPartial = "partial";
inline constexpr const char* padChanged = "changed";
inline constexpr const char* padMissing = "missing";
inline constexpr const char* padError = "error";
inline constexpr const char* menuRename = "Rename...";
inline constexpr const char* menuColour = "Colour";
inline constexpr const char* menuNoColour = "No colour";
inline constexpr const char* menuCopyPad = "Copy pad";
inline constexpr const char* menuPastePad = "Paste pad";
inline constexpr const char* menuClearPad = "Clear pad";
inline constexpr const char* renameTitle = "Rename pad";
inline constexpr const char* renamePrompt = "Name (empty = from the sound)";
inline constexpr const char* ok = "OK";
inline constexpr const char* cancel = "Cancel";
inline constexpr const char* browse = "Browse...";
inline constexpr const char* tipBrowse = "Open the Browser to choose a sound for this pad";
inline constexpr const char* noSoundOnPad = "No sound on this pad. Drag one here from the Browser, or click Browse.";
inline constexpr const char* emptyKitTitle = "Import your recordings";
inline constexpr const char* emptyKitText =
    "DrumBlend plays your own multi-mic drum recordings. All you need is a folder with one audio file per microphone "
    "per hit. The import reads the names, checks the recordings and builds a library; you can also drop the folder "
    "anywhere on this window.";
inline constexpr const char* openLibrary = "Open library folder...";
inline constexpr const char* tipOpenLibrary = "Choose a DrumBlend library folder (made by the import)";

inline const juce::String velocityMapTitle = juce::String::fromUTF8 ("VELOCITY \xc3\x97 MIC MAP");
inline const juce::String velocityMapHint =
    juce::String::fromUTF8 ("drag boundaries \xc2\xb7 click a layer to edit its blend \xc2\xb7 "
                            "right-click for more");
inline constexpr const char* tipVelocityMap =
    "Each row is a velocity layer, as tall as its velocity range. The bar shows its mic blend. Click a row to edit "
    "that layer's blend; drag the line between rows to move the boundary (Shift = fine).";
inline constexpr const char* inheritTag = "inherit";
inline constexpr const char* overrideTag = "override";
inline constexpr const char* layerDisabled = "off";
inline constexpr const char* menuOverride = "Own blend for this layer (Override)";
inline constexpr const char* menuInherit = "Use the pad blend (Inherit)";
inline constexpr const char* menuCopyPadToLayer = "Copy pad blend to this layer";
inline constexpr const char* menuCopyLayerToAll = "Copy this layer's blend to all layers";
inline constexpr const char* menuDisableLayer = "Disable layer";
inline constexpr const char* menuEnableLayer = "Enable layer";
inline constexpr const char* menuLockLayer = "Play only this layer (Layer lock)";
inline constexpr const char* menuUnlockLayer = "Unlock layer";
inline constexpr const char* menuResetZones = "Reset velocity ranges to library";
inline constexpr const char* boundaryTitle = "Layer boundary";
inline constexpr const char* boundaryPrompt = "Lowest velocity of the upper layer (2-127)";

inline constexpr const char* curve = "Curve";
inline constexpr const char* tipCurve = "Velocity curve: how hard you need to play. Drag the graph up/down; "
                                        "the handles at the ends set the lowest and highest velocity.";
inline constexpr const char* fixedVelocity = "Fixed";
inline constexpr const char* tipFixedVelocity = "Every note plays at the same velocity";
inline constexpr const char* dynamics = "Dyn";
inline constexpr const char* tipDynamics = "Dynamics within a layer: how much quieter the softest hit of a layer is "
                                           "than its hardest (dB)";
inline constexpr const char* range = "Range";
inline constexpr const char* tipRange = "Extra velocity range: more difference between soft and hard notes (dB)";
inline constexpr const char* layerLock = "Layer lock";
inline constexpr const char* tipLayerLock = "Play one layer for every velocity (velocity still sets the level)";
inline constexpr const char* off = "Off";
inline constexpr const char* roundRobin = "RR";
inline constexpr const char* tipRoundRobin = "Round robin: which take of a layer plays next";
inline constexpr const char* rrCycle = "Cycle";
inline constexpr const char* rrRandom = "Random";
inline constexpr const char* crossfade = "XFade";
inline constexpr const char* tipCrossfade = "Crossfade between neighbouring layers (velocity steps)";
inline constexpr const char* crossfadeWarning =
    "Crossfading plays two different takes at once. This can cause flamming or phasing on drums.";

inline constexpr const char* playbackTitle = "PLAYBACK";
inline constexpr const char* tune = "Tune";
inline constexpr const char* fine = "Fine";
inline constexpr const char* start = "Start";
inline constexpr const char* attack = "Attack";
inline constexpr const char* hold = "Hold";
inline constexpr const char* decay = "Decay";
inline constexpr const char* release = "Release";
inline constexpr const char* tipTune = "Tuning in semitones";
inline constexpr const char* tipFine = "Fine tuning in cents";
inline constexpr const char* tipStart = "Skip the start of the sound (ms)";
inline constexpr const char* tipAttack = "Fade-in time (ms)";
inline constexpr const char* tipHold = "Time at full level before the decay starts (ms)";
inline constexpr const char* tipDecay = "Decay time; Off = the sound plays to its end";
inline constexpr const char* tipRelease = "Fade-out time after note-off in Gate mode (ms)";
inline constexpr const char* trigger = "Trigger";
inline constexpr const char* tipTrigger = "One-shot plays to the end; Gate stops when the note is released";
inline constexpr const char* oneShot = "One-shot";
inline constexpr const char* gate = "Gate";
inline constexpr const char* choke = "Choke";
inline constexpr const char* tipChoke = "Pads in the same choke group cut each other off (e.g. open and closed hi-hat)";
inline constexpr const char* chokeTime = "Choke ms";
inline constexpr const char* tipChokeTime = "Fade-out time when this pad is choked (ms)";
inline constexpr const char* selfChoke = "Self-choke";
inline constexpr const char* tipSelfChoke = "Mono per pad: a new hit fades out the previous hit of this pad";
inline constexpr const char* poly = "Poly";
inline constexpr const char* tipPoly = "How many hits of this pad can ring at once";
inline constexpr const char* output = "Output";
inline constexpr const char* tipOutput = "Output of this pad: Main, or one of the extra outputs for separate mixer "
                                         "channels in the host";
inline constexpr const char* outputMain = "Main";
inline constexpr const char* outputAux = "Aux ";
inline const juce::String auxInactive = juce::String::fromUTF8 (" not active in host \xe2\x86\x92 playing on Main");
inline constexpr const char* align = "Align";
inline constexpr const char* tipAlignMode = "Mic timing: as recorded, aligned by the library, or your own (Align view)";
inline constexpr const char* alignAsRecorded = "As recorded";
inline constexpr const char* alignLibrary = "Library";
inline constexpr const char* alignCustom = "Custom";
inline constexpr const char* tight = "Tight";
inline constexpr const char* tipTight = "Tight timing: every hit starts at its onset, so soft and hard hits feel the "
                                        "same";

inline constexpr const char* blendTitle = "MIC BLEND";
inline constexpr const char* tipBlendPad = "Drag the dot to blend the mics. Corners = one mic, edges = two mics. "
                                           "Double-click a corner for 100 %; Shift-drag stays on the nearest edge.";
inline constexpr const char* tipMicShare = "Share of this mic in the blend";
inline constexpr const char* tipMicFree = "Level of this mic (Free mode)";
inline constexpr const char* tipMicPolarity = "Invert this mic's polarity on this pad";
inline constexpr const char* mode = "Mode";
inline constexpr const char* tipBlendMode = "Linked: the mics share 100 % and the level stays the same. Free: every "
                                            "mic has its own level.";
inline constexpr const char* linked = "Linked";
inline constexpr const char* freeMode = "Free";
inline constexpr const char* law = "Law";
inline constexpr const char* tipBlendLaw = "How shares become levels. Smart keeps the loudness constant using measured "
                                           "mic correlation.";
inline constexpr const char* lawLibrary = "Library";
inline constexpr const char* lawLinear = "Linear";
inline constexpr const char* lawEqualPower = "Equal power";
inline constexpr const char* lawCompromise = "Compromise";
inline constexpr const char* lawSmart = "Smart";
inline constexpr const char* editing = "Editing: ";
inline constexpr const char* editingPad = "Pad";
inline constexpr const char* tipEditing = "Which blend you are editing: the pad's, or one layer's own blend. Click "
                                          "here to return to the pad blend.";
inline constexpr const char* blendMenu = "Blend...";
inline constexpr const char* tipBlendMenu = "Copy and paste blends";
inline constexpr const char* menuCopyBlendAll = "Copy blend to all pads";
inline constexpr const char* menuCopyBlendCategory = "Copy blend to pads of the same category";
inline constexpr const char* menuCopyBlend = "Copy blend";
inline constexpr const char* menuPasteBlend = "Paste blend";
inline constexpr const char* menuResetLayer = "Reset layer to Inherit";
inline constexpr const char* freeModeNoPad = "Free mode: every mic has its own fader";
inline constexpr const char* oneMicNoPad = "One mic: nothing to blend";

// Mixer view
inline constexpr const char* padChannels = "PAD CHANNELS";
inline constexpr const char* micVcas = "MIC VCAs";
inline constexpr const char* master = "MASTER";
inline constexpr const char* micRack = "mics";
inline constexpr const char* tipMicRack = "Show or hide the mic blend in every strip";
inline constexpr const char* narrow = "Narrow";
inline constexpr const char* tipNarrow = "Narrow strips";
inline constexpr const char* pan = "Pan";
inline constexpr const char* width = "Width";
inline constexpr const char* tipPan = "Pan (mono mics) / balance (stereo mics)";
inline constexpr const char* tipWidth = "Stereo width of the stereo mics (100 % = as recorded)";
inline constexpr const char* tipPadPolarity = "Invert the polarity of the whole pad";
inline constexpr const char* tipMute = "Mute";
inline constexpr const char* tipSolo = "Solo (Alt/Option-click: solo only this one)";
inline constexpr const char* tipFader = "Level. Drag (Shift = fine), double-click or Alt-click = 0 dB, Ctrl/Cmd-click "
                                        "= type a value, wheel = 0.5 dB steps, right-click for more.";
inline constexpr const char* tipMicVca = "Level of this mic on every pad";
inline constexpr const char* tipMeter = "Peak and RMS level; click the red LED to clear the clip indicator";
inline constexpr const char* tipCorrelation = "Stereo correlation: +1 = mono, 0 = wide, below 0 = phase problems";
inline constexpr const char* tipLoudness = "Momentary loudness (LUFS, 400 ms)";
inline constexpr const char* lufs = "LUFS";
inline constexpr const char* mutedShort = "M";
inline constexpr const char* soloShort = "S";
inline const juce::String polarityShort = juce::String::fromUTF8 ("\xc3\x98"); // Ø
inline constexpr const char* resetValue = "Reset to default";
inline constexpr const char* copyValue = "Copy value";
inline constexpr const char* pasteValue = "Paste value";
inline constexpr const char* unusedMic = "(unused)";

// Align view
inline constexpr const char* pad = "Pad";
inline constexpr const char* layer = "Layer";
inline constexpr const char* loudestLayer = "Loudest";
inline constexpr const char* allLayers = "All";
inline constexpr const char* take = "Take";
inline constexpr const char* refMic = "Ref mic";
inline constexpr const char* tipAlignPad = "Which pad to align (also selects it in the other views)";
inline constexpr const char* tipAlignLayer = "Which velocity layer to show and to measure (Loudest = the hardest hits)";
inline constexpr const char* tipAlignTake = "Which take (round robin) of the layer to show and to play";
inline constexpr const char* tipRefMic = "The mic the others are aligned to";
inline constexpr const char* autoAlign = "Auto-align";
inline constexpr const char* tipAutoAlign = "Measure the mic timing and polarity and apply it (Custom)";
inline constexpr const char* aligning = "Aligning...";
inline constexpr const char* alignBy = "Align by";
inline constexpr const char* byCorrelation = "Correlation";
inline constexpr const char* byOnset = "Transient onset";
inline constexpr const char* tipAlignBy = "Correlation lines up the low/mid content; Transient onset lines up the "
                                          "attacks";
inline constexpr const char* resetToLibrary = "Reset to library";
inline constexpr const char* tipResetToLibrary = "Back to the library's alignment and polarity";
inline constexpr const char* zoom = "Zoom";
inline constexpr const char* tipZoom = "Time shown after the hit (ms)";
inline constexpr const char* overlay = "Overlay";
inline constexpr const char* tipOverlay = "Draw all mics on top of each other";
inline constexpr const char* auditionSum = "Play sum";
inline constexpr const char* tipAuditionSum = "Play the selected take with the current blend and alignment";
inline constexpr const char* refOnly = "Play ref only";
inline constexpr const char* tipRefOnly = "Play only the reference mic";
inline constexpr const char* abAligned = "A: aligned";
inline constexpr const char* abRaw = "B: as recorded";
inline constexpr const char* tipAb = "Play the take as aligned (A) or as recorded (B), at the same loudness";
inline constexpr const char* sumTrace = "SUM";
inline constexpr const char* offsetMs = "offset";
inline constexpr const char* correlation = "corr";
inline constexpr const char* polarityHint = "polarity?";
inline constexpr const char* tipWaveform = "Drag a waveform left/right to change its timing (Shift = fine)";
inline constexpr const char* tipOffset = "Start offset of this mic: positive = it starts earlier";
inline constexpr const char* smartGain = "Smart gain: ";
inline constexpr const char* lowConfidence = "Low confidence: ";
inline constexpr const char* lowConfidenceNone = "Low-confidence warnings: none";
inline constexpr const char* asRecordedUnavailable = "As recorded unavailable (files were aligned per hit at import)";
inline constexpr const char* alignNoSound = "Load a sound on this pad to see its mics.";
inline constexpr const char* ref = "ref";

// Browser view
inline constexpr const char* categories = "CATEGORIES";
inline constexpr const char* tipCategories = "Filter sounds by category";
inline constexpr const char* allCategories = "All";
inline constexpr const char* tags = "TAGS";
inline constexpr const char* tipTag = "Show only sounds with this tag";
inline constexpr const char* search = "Search sounds";
inline constexpr const char* tipSearch = "Search by name, category or tag";
inline constexpr const char* columnName = "Name";
inline constexpr const char* columnCategory = "Category";
inline constexpr const char* columnTags = "Tags";
inline constexpr const char* columnLayers = "Layers";
inline constexpr const char* columnRr = "RR";
inline constexpr const char* columnMics = "Mics";
inline constexpr const char* preview = "PREVIEW";
inline constexpr const char* play = "Play";
inline constexpr const char* tipPlay = "Play the selected sound (on Main, -6 dB)";
inline constexpr const char* blend = "Blend";
inline constexpr const char* tipPreviewMic = "Play one mic alone, or the library's blend";
inline constexpr const char* loadToPad = "Load to pad";
inline constexpr const char* tipLoadToPad = "Load the selected sound onto a pad";
inline constexpr const char* loadToSelected = "Selected pad";
inline constexpr const char* keepBlend = "Keep pad blend when swapping";
inline constexpr const char* tipKeepBlend = "Keep the pad's blend, alignment and mixer settings when you load another "
                                            "sound onto it";
inline constexpr const char* library = "Library";
inline constexpr const char* tipLibrary = "Which library the Browser shows";
inline constexpr const char* addLibrary = "Add library folder...";
inline constexpr const char* removeLibrary = "Remove from list";
inline constexpr const char* tipRemoveLibrary = "Remove this library from the list (the files stay on disk)";
inline constexpr const char* notALibrary = "Not a DrumBlend library: ";
inline constexpr const char* noSounds = "No sounds match.";
inline constexpr const char* velocity = "Velocity";
inline constexpr const char* tipPreviewVelocity = "Velocity of the preview";

// Settings panel
inline constexpr const char* settingsTitle = "SETTINGS";
inline constexpr const char* close = "Close";
inline constexpr const char* tipCloseSettings = "Close settings";
inline constexpr const char* libraries = "Libraries";
inline constexpr const char* memory = "Memory";
inline constexpr const char* memoryUsed = "Process RAM: ";
inline constexpr const char* storageFormat = "Storage format";
inline constexpr const char* tipStorageFormat = "Sample precision in RAM (Float32 fastest, Int24 -25%, Int16 Eco -50%)";
inline constexpr const char* formatFloat32 = "Float32";
inline constexpr const char* formatInt24 = "Int24 (-25%)";
inline constexpr const char* formatInt16 = "Int16 Eco (-50%)";
inline constexpr const char* memoryBudget = "Memory budget";
inline constexpr const char* tipMemoryBudget = "Process-wide sample RAM budget (shared by all instances)";
inline constexpr const char* budgetAuto = "Auto (50% RAM)";
inline constexpr const char* overBudgetPolicy = "Over budget";
inline constexpr const char* tipOverBudgetPolicy =
    "Action when a session loads above 85% of physical RAM without an editor";
inline constexpr const char* policyReduceRr = "2 RRs then Int16";
inline constexpr const char* policyCompact = "Int16 Eco";
inline constexpr const char* policyLoadAnyway = "Load anyway";
inline constexpr const char* memoryPagingWarning = "High RAM (>70%): paging may cause dropouts";
inline constexpr const char* purgeMic = "Purge";
inline constexpr const char* purgedBadge = "Purged - click";
inline constexpr const char* tipPurgeMic = "Unload this mic from RAM across all pads";
inline constexpr const char* tipUnpurgeMic = "Purged - click to reload this mic into RAM";
inline constexpr const char* purgeConfirmTitle = "Purge microphone?";
inline constexpr const char* purgeConfirmPrompt =
    "Pads currently use this microphone above 0%. Unload it from RAM anyway?";
inline constexpr const char* overBudgetTitle = "MEMORY BUDGET EXCEEDED";
inline constexpr const char* overBudgetLoadAnyway = "Load anyway";
inline constexpr const char* overBudgetCompact = "Switch to Int16 Eco";
inline constexpr const char* overBudgetPurge = "Purge 0% mics";
inline constexpr const char* overBudgetLimitRr = "Keep 2 RRs/layer";
inline constexpr const char* overBudgetCancel = "Cancel";
inline constexpr const char* highRateHint =
    "Tip: 96/192 kHz sources double or quadruple kit RAM; consider Consolidate at 48 kHz (MEM-13).";
inline constexpr const char* sound = "Sound";
inline constexpr const char* maxVoices = "Max voices";
inline constexpr const char* tipMaxVoices = "Voice limit (applies when the host restarts audio)";
inline constexpr const char* qualityRealtime = "Quality (playing)";
inline constexpr const char* qualityOffline = "Quality (bounce)";
inline constexpr const char* tipQuality = "Interpolation quality when sounds are pitched or the sample rate differs";
inline constexpr const char* qualityEco = "Eco";
inline constexpr const char* qualityStandard = "Standard";
inline constexpr const char* qualityHigh = "High";
inline constexpr const char* qualityUltra = "Ultra";
inline constexpr const char* stealFade = "Steal fade";
inline constexpr const char* tipStealFade = "Fade when a voice is cut off to make room (ms)";
inline constexpr const char* panLaw = "Pan law";
inline constexpr const char* tipPanLaw = "Level of a mono mic panned to the centre";
inline constexpr const char* resetRr = "Reset round robin on play";
inline constexpr const char* tipResetRr = "Start every round robin from the first take when the host starts playing, "
                                          "so bounces are the same every time";
inline constexpr const char* display = "Display";
inline constexpr const char* noteNames = "Note names";
inline constexpr const char* tipNoteNames = "How MIDI note numbers are named (Logic: C3 = 60, FL Studio: C5 = 60)";
inline constexpr const char* guiScale = "Window scale";
inline constexpr const char* tipGuiScale = "Size of this window; also the default for new windows";
inline constexpr const char* tooltips = "Show tooltips";
inline constexpr const char* tipTooltips = "Show help tooltips when hovering controls";
inline constexpr const char* about = "About";
inline constexpr const char* licences = "Built with JUCE (juce.com). Licence information ships with the installer.";
inline constexpr const char* restartNote = "applies when the host restarts audio";

// Presets, undo (M6)
inline constexpr const char* previousKit = "<";
inline constexpr const char* nextKit = ">";
inline constexpr const char* tipPreviousKit = "Previous kit";
inline constexpr const char* tipNextKit = "Next kit";
inline constexpr const char* tipPresetMenu =
    "Kits: starter kits, your kits, save, mixes. * = changed since loading or saving";
inline constexpr const char* save = "Save";
inline constexpr const char* tipSave = "Save the kit (asks for a name the first time)";
inline constexpr const char* undo = "Undo";
inline constexpr const char* redo = "Redo";
inline constexpr const char* tipUndo = "Undo the last change";
inline constexpr const char* tipRedo = "Redo";
inline constexpr const char* menuStarterKits = "Starter kits";
inline constexpr const char* menuYourKits = "Your kits";
inline constexpr const char* menuNoKits = "(none saved yet)";
inline constexpr const char* menuSaveKitAs = "Save kit as...";
inline constexpr const char* menuAutoFill = "Fill empty pads from the library";
inline constexpr const char* menuMixes = "Mixes";
inline constexpr const char* menuSaveMixAs = "Save mix as...";
inline constexpr const char* menuShowPresets = "Show presets folder";
inline constexpr const char* saveKitTitle = "Save kit";
inline constexpr const char* saveMixTitle = "Save mix";
inline constexpr const char* saveBlendTitle = "Save blend";
inline constexpr const char* namePrompt = "Name";
inline constexpr const char* replaceTitle = "Replace preset?";
inline constexpr const char* replacePrompt = "A preset with this name already exists. Replace it?";
inline constexpr const char* replace = "Replace";
inline constexpr const char* autoFillNoLibrary = "Open a library in the Browser first.";
inline constexpr const char* autoFillDone = " pads filled from ";
inline constexpr const char* menuSaveBlend = "Save blend...";
inline constexpr const char* menuLoadBlend = "Load blend";

// MIDI learn, notes, relink (M6)
inline constexpr const char* menuMidiLearn = "MIDI learn";
inline constexpr const char* menuStopLearn = "Stop MIDI learn";
inline constexpr const char* menuForgetCc = "Forget MIDI CC ";
inline constexpr const char* statusLearningCc = "MIDI learn: move a knob or fader on your controller";
inline constexpr const char* statusLearningNote = "MIDI learn: play the note for ";
inline constexpr const char* menuLearnNote = "MIDI learn note";
inline constexpr const char* menuNotes = "Notes and channel...";
inline constexpr const char* notesTitle = "Notes and channel";
inline constexpr const char* notesPrompt = "Up to 4 MIDI note numbers (e.g. 38 40) and the channel (0 = any)";
inline constexpr const char* notesField = "Notes";
inline constexpr const char* channelField = "Channel";
inline constexpr const char* menuLocateLibrary = "Locate library...";
inline constexpr const char* tipLocateLibrary = "Point to the folder of a moved or re-imported library";

// Library manager (M5b, §6.13)
inline constexpr const char* importRecordings = "Import your recordings...";
inline constexpr const char* importButton = "Import...";
inline constexpr const char* tipImport = "Import a folder of recordings as a new library";
inline constexpr const char* offline = "(offline)";
inline constexpr const char* libAddExisting = "Add existing...";
inline constexpr const char* tipLibAddExisting = "Add a library folder made earlier (or on another computer)";
inline constexpr const char* libAddSounds = "Add sounds...";
inline constexpr const char* tipLibAddSounds = "Import more recordings into this library (same mics)";
inline constexpr const char* libReimport = "Re-import";
inline constexpr const char* tipLibReimport =
    "Import the same recordings again; only changed sounds are analysed again";
inline constexpr const char* libConvert = "Convert...";
inline constexpr const char* tipLibConvert =
    "Switch between using the recordings in place and copying them into the library";
inline constexpr const char* libRename = "Rename...";
inline constexpr const char* tipLibRename = "Rename this library";
inline constexpr const char* libRelocate = "Relocate source...";
inline constexpr const char* tipLibRelocate = "The recordings moved: point to their new folder";
inline constexpr const char* libEditMics = "Edit mics...";
inline constexpr const char* tipLibEditMics =
    "Edit mic names, colours, kinds, default weights and order without re-importing";
inline constexpr const char* editMicsTitle = "EDIT MICROPHONES";
inline constexpr const char* editMicsReimport = "Change IDs / channels (re-import)...";
inline constexpr const char* saveMics = "Save";
inline constexpr const char* libReport = "Report";
inline constexpr const char* tipLibReport = "Open the import report of this library";
inline constexpr const char* libRemove = "Remove...";
inline constexpr const char* tipLibRemove = "Remove this library from the list (your recordings are never deleted)";
inline constexpr const char* libRenameTitle = "Rename library";
inline constexpr const char* libRemoveTitle = "Remove library?";
inline constexpr const char* libRemovePrompt =
    "Remove it from the list of libraries. Your recordings are never deleted.";
inline constexpr const char* libUsedBy = "Pads in this kit that use it: ";
inline constexpr const char* libDeleteTitle = "Also delete the library folder?";
inline constexpr const char* libDeletePrompt =
    "The library folder holds the library's analysis files and, for a consolidated library, its copied audio. "
    "Your original recordings are not touched. This cannot be undone.";
inline constexpr const char* libDelete = "Delete folder";
inline constexpr const char* libNoSource = "The folder of the recordings is not known; use Relocate source first.";
inline constexpr const char* libNoReport = "This library has no import report.";
inline constexpr const char* remove = "Remove";

// Import Wizard (M5b, §14.4.7)
inline constexpr const char* wizardTitle = "IMPORT";
inline constexpr const char* stepSource = "Source";
inline constexpr const char* stepMap = "Map";
inline constexpr const char* stepMics = "Mics";
inline constexpr const char* stepLayers = "Layers";
inline constexpr const char* stepValidate = "Validate";
inline constexpr const char* stepAnalyse = "Analyse";
inline constexpr const char* stepReview = "Review";
inline constexpr const char* stepWrite = "Write";
inline constexpr const char* back = "Back";
inline constexpr const char* next = "Next";
inline constexpr const char* tipCancelImport = "Close the import (you can save the session to continue later)";
inline constexpr const char* chooseSource = "Choose folder...";
inline constexpr const char* tipChooseSource = "The folder with your recordings: one audio file per mic per hit";
inline constexpr const char* sourceIntro =
    "Choose the folder with your recordings: one audio file (WAV, AIFF or FLAC) per microphone per hit. "
    "Sub-folders are included. Your files are never changed.";
inline constexpr const char* resumeSession = "Resume session...";
inline constexpr const char* tipResumeSession = "Continue an import you saved earlier";
inline constexpr const char* libraryNameLabel = "Library name";
inline constexpr const char* namingLabel = "Naming";
inline constexpr const char* tipNamingPreset = "Common naming schemes; the Map step shows how each file is read";
inline constexpr const char* detected = "Detected: ";
inline constexpr const char* confidence = "confidence";
inline constexpr const char* quickImport = "Import with recommended settings";
inline constexpr const char* tipQuickImport = "The naming was recognised and nothing needs a decision: import now";
inline constexpr const char* filesFound = " audio files";
inline constexpr const char* filesUnsupported = " files not imported";
inline constexpr const char* checking = "Checking...";
inline constexpr const char* patternLabel = "Pattern";
inline constexpr const char* regexMode = "Regex";
inline constexpr const char* tipRegexMode = "Write a regular expression instead of a token pattern";
inline constexpr const char* tipPattern = "How file names are read: {sound} {mic} {layer} {rr} {category} {ignore}, "
                                          "\"*\" for anything; start with re: for a regular expression";
inline constexpr const char* tipToken = "Insert this token into the pattern";
inline constexpr const char* mapped = " of the files are read";
inline constexpr const char* notMapped = "not read";
inline constexpr const char* assignSelected = "Assign selected...";
inline constexpr const char* tipAssign = "Set sound, mic, layer or take of the selected files by hand (empty = keep)";
inline constexpr const char* clearAssignment = "Clear assignment";
inline constexpr const char* tipClearAssignment = "Read the selected files with the pattern again";
inline constexpr const char* assignTitle = "Assign files";
inline constexpr const char* columnFile = "File";
inline constexpr const char* columnSound = "Sound";
inline constexpr const char* columnMic = "Mic";
inline constexpr const char* columnLayer = "Layer";
inline constexpr const char* columnTake = "Take";
inline constexpr const char* tokensTitle = "Mic names in the files";
inline constexpr const char* micsTitle = "Microphones";
inline constexpr const char* tipTokenTarget = "Which microphone these files are (several names can be one mic)";
inline constexpr const char* newMic = "(new mic)";
inline constexpr const char* excluded = "(not imported)";
inline constexpr const char* tipMicInclude = "Import this mic";
inline constexpr const char* tipMicId =
    "Stable ID of the mic (lowercase); the same ID in two libraries is the same mic";
inline constexpr const char* tipMicName = "Display name";
inline constexpr const char* tipMicShort = "Short name for mixer strips (3-4 letters)";
inline constexpr const char* tipMicKind = "Close, overhead, room or other";
inline constexpr const char* tipMicWeight = "Share of this mic in a new pad's blend";
inline constexpr const char* tipMicReference = "The mic the others are timed against (usually the closest one)";
inline constexpr const char* tipMicColour = "Colour of this mic everywhere";
inline constexpr const char* tipMicUp = "Move up (the order of the mixer and blend)";
inline constexpr const char* tipStereoPair = "Left and right files of one stereo mic";
inline constexpr const char* referenceAuto = "Reference: the earliest mic";
inline constexpr const char* mapToExisting = "Same mics as";
inline constexpr const char* tipMapToExisting =
    "Use the mic IDs of a library you imported before, so kits can mix sounds "
    "from both";
inline constexpr const char* none = "(none)";
inline constexpr const char* resuggestMics = "Suggest again";
inline constexpr const char* tipResuggestMics = "Make a fresh mic setup from the names in the files";
inline constexpr const char* layerSource = "Velocity layers from";
inline constexpr const char* layerFromToken = "File names";
inline constexpr const char* layerFromFolder = "Sub-folders";
inline constexpr const char* layerFromLoudness = "Loudness";
inline constexpr const char* tipLayerSource = "Read the layer from file names, sub-folder names, or sort hits into "
                                              "layers by loudness";
inline constexpr const char* dynamicNames = "Dynamics words";
inline constexpr const char* tipDynamicNames = "Words for dynamics in the names, softest first (e.g. pp p mp mf f ff)";
inline constexpr const char* clusters = "Layers (0 = auto)";
inline constexpr const char* tipClusters = "How many layers to make from loudness";
inline constexpr const char* rangesLabel = "Velocity ranges";
inline constexpr const char* tipRanges = "How the 1-127 velocity range is divided between the layers";
inline constexpr const char* rangeLoudness = "By loudness";
inline constexpr const char* rangeEqual = "Equal";
inline constexpr const char* rangeToken = "From the names";
inline constexpr const char* rangeCustom = "Custom";
inline constexpr const char* maxTakes = "Max takes";
inline constexpr const char* tipMaxTakes = "Round robins kept per layer (1-16)";
inline constexpr const char* applyScope = "Apply to";
inline constexpr const char* tipApplyScope = "Apply layer settings to all sounds, one category, or only this sound";
inline constexpr const char* scopeAll = "All sounds";
inline constexpr const char* scopeSound = "This sound";
inline constexpr const char* templateLabel = "Template";
inline constexpr const char* tipTemplate = "Apply a layer template to all sounds or the chosen category";
inline constexpr const char* saveTemplate = "Save...";
inline constexpr const char* tipSaveTemplate = "Save the current layer settings as a reusable template";
inline constexpr const char* saveTemplateTitle = "Save layer template";
inline constexpr const char* measuringLoudness = "Measuring loudness...";
inline constexpr const char* mergeLayers = "Merge";
inline constexpr const char* tipMergeLayers = "Merge the selected layer into its neighbour";
inline constexpr const char* splitLayer = "Split";
inline constexpr const char* tipSplitLayer = "Split the selected layer in two by measured loudness";
inline constexpr const char* renameLayer = "Rename...";
inline constexpr const char* tipRenameLayer = "Rename the selected layer";
inline constexpr const char* orderByLoudness = "Order by loudness";
inline constexpr const char* tipOrderByLoudness = "Sort this sound's layers from softest to loudest";
inline constexpr const char* excludeHit = "Exclude hit";
inline constexpr const char* includeHit = "Include hit";
inline constexpr const char* tipExcludeHit = "Exclude or restore the selected hit as a bad take";
inline constexpr const char* moveHit = "Move hit...";
inline constexpr const char* tipMoveHit = "Move the selected hit into another layer";
inline const juce::String scatterHint =
    juce::String::fromUTF8 ("Click a hit to select \xc2\xb7 drag dashed lines to adjust clusters");
inline constexpr const char* columnHits = "Hits";
inline constexpr const char* analysing = "Analysing...";
inline constexpr const char* runAgain = "Check again";
inline constexpr const char* tipRunAgain = "Run the checks again with your decisions";
inline constexpr const char* applyRecommended = "Apply recommended fixes";
inline constexpr const char* tipApplyRecommended =
    "Use the recommended fix for every warning (errors need your choice)";
inline constexpr const char* groupByCheck = "By check";
inline constexpr const char* groupBySound = "By sound";
inline constexpr const char* tipGroupBy = "Group findings by check or by sound";
inline constexpr const char* techDetails = "Technical details";
inline constexpr const char* tipTechDetails = "Show or hide per-file measurements and paths";
inline constexpr const char* noIssues = "No problems found.";
inline constexpr const char* blockingIssues = " need a decision before writing";
inline constexpr const char* tipIssueAction = "What to do about this";
inline constexpr const char* showSound = "Show sound";
inline constexpr const char* tipShowSound = "Open this sound in Review";
inline constexpr const char* acknowledge = "accept";
inline constexpr const char* soundsLabel = "SOUNDS";
inline constexpr const char* playHit = "Play hit";
inline constexpr const char* tipPlayHit = "Play this take with the measured settings";
inline constexpr const char* soloMicLabel = "Mic";
inline constexpr const char* trimLabel = "Trim";
inline constexpr const char* offsetLabel = "Offset";
inline constexpr const char* polarityLabel = "Polarity";
inline constexpr const char* tipReviewTrim = "Level correction of this mic for this sound (dB)";
inline constexpr const char* tipReviewOffset = "Timing of this mic against the reference (samples)";
inline constexpr const char* tipReviewPolarity = "Invert this mic";
inline constexpr const char* tipReviewConfidence = "Alignment confidence (0-1); below 0.30 is marked low confidence";
inline constexpr const char* hitCorrectionTitle = "Take correction";
inline constexpr const char* hitOffsetLabel = "Hit offset";
inline constexpr const char* hitGainLabel = "Hit gain";
inline constexpr const char* hitDcLabel = "DC";
inline constexpr const char* tipHitCorrection = "Per-hit correction for the selected take and mic";
inline constexpr const char* resetSound = "Undo my changes";
inline constexpr const char* tipResetSound = "Back to the measured values for this sound";
inline constexpr const char* availability = "Mics per sound";
inline constexpr const char* outputModeLabel = "Output";
inline constexpr const char* outputReference = "Use the recordings where they are";
inline constexpr const char* outputConsolidate = "Copy into the library folder";
inline constexpr const char* tipOutputMode = "In place is fastest but the recordings must stay where they are. Copying "
                                             "keeps the library together (e.g. on a removable drive).";
inline constexpr const char* targetFolder = "Library folder";
inline constexpr const char* tipTargetFolder = "Where the library is written";
inline constexpr const char* chooseTarget = "Change...";
inline constexpr const char* sampleRateLabel = "Sample rate";
inline constexpr const char* keepRate = "Keep";
inline constexpr const char* tipSampleRate = "Copies can be converted to one sample rate";
inline constexpr const char* formatNote = "24-bit WAV (32-bit float sources stay float)";
inline constexpr const char* diskEstimate = "Disk space: ";
inline constexpr const char* ramEstimate = "RAM with every sound loaded: ";
inline constexpr const char* saveProfile = "Save profile...";
inline constexpr const char* tipSaveProfile = "Save these settings to reuse for the next recording session";
inline constexpr const char* loadProfile = "Load profile...";
inline constexpr const char* tipLoadProfile = "Use the settings of an earlier import";
inline constexpr const char* startImport = "Start";
inline constexpr const char* tipStartImport = "Write the library";
inline constexpr const char* writing = "Writing...";
inline constexpr const char* written = "The library is ready.";
inline constexpr const char* openReport = "Open report";
inline constexpr const char* done = "Done";
inline constexpr const char* saveSessionTitle = "Save the import?";
inline constexpr const char* saveSessionPrompt = "Save this import session to continue it later?";
inline constexpr const char* saveSession = "Save session";
inline constexpr const char* discard = "Close without saving";
inline constexpr const char* dropToImport = "Drop the folder to import it";
} // namespace drumblend::strings
