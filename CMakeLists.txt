cmake_minimum_required(VERSION 3.25)

# These must be set before project() to take effect.
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures (Universal)")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # static CRT, no VC++ redist (SPEC 16.2)

include(cmake/GitVersion.cmake)
drumblend_get_version(DRUMBLEND_VERSION DRUMBLEND_VERSION_FULL)

project(DrumBlend VERSION ${DRUMBLEND_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DRUMBLEND_COPY_PLUGIN "Copy built plug-ins to the system plug-in folders after building" OFF)
option(DRUMBLEND_BUILD_TESTS "Build the unit tests" ON)
# Link-time optimisation of the plug-in in Release builds. Slow to link; CI turns it off except for release tags.
option(DRUMBLEND_LTO "Link-time optimisation for the plug-in (Release)" ON)
set(DRUMBLEND_VST3_COPY_DIR "" CACHE PATH
    "Optional VST3 destination for DRUMBLEND_COPY_PLUGIN, e.g. a user-writable folder the DAW scans")

# ---------------------------------------------------------------------------------------------------------------------
# Product identity. Parameterised via CMake cache variables so each licensed studio build can supply its own branding
# and identifiers without modifying the repository (SPEC Q11). Frozen forever per studio once a build leaves the team
# (SPEC P-6): changing codes or bundle ID breaks every saved user session.
set(DB_COMPANY_NAME      "ClientCompany"               CACHE STRING "Company / studio display name (white-label)")
set(DB_PRODUCT_NAME      "DrumBlend"                   CACHE STRING "Product / plug-in display name (white-label)")
set(DB_BUNDLE_ID         "com.clientcompany.drumblend" CACHE STRING "macOS reverse-DNS bundle identifier (frozen per studio)")
set(DB_MANUFACTURER_CODE "Ccmp"                        CACHE STRING "4-char AU/VST3 manufacturer code (>=1 uppercase)")
set(DB_PLUGIN_CODE       "Dbld"                        CACHE STRING "4-char AU/VST3 plug-in code (first upper, rest lower)")

# Fail fast at configure time if a studio supplies invalid 4-char AU/VST3 codes.
# Note: CMake's regex engine does not support {n} quantifiers, so repeat character classes explicitly.
string(LENGTH "${DB_MANUFACTURER_CODE}" _db_mfr_len)
if(NOT _db_mfr_len EQUAL 4 OR NOT "${DB_MANUFACTURER_CODE}" MATCHES "^[A-Za-z0-9][A-Za-z0-9][A-Za-z0-9][A-Za-z0-9]$" OR NOT "${DB_MANUFACTURER_CODE}" MATCHES "[A-Z]")
    message(FATAL_ERROR "DB_MANUFACTURER_CODE must be 4 ASCII alphanumeric chars with at least one uppercase letter (got '${DB_MANUFACTURER_CODE}')")
endif()
string(LENGTH "${DB_PLUGIN_CODE}" _db_plg_len)
if(NOT _db_plg_len EQUAL 4 OR NOT "${DB_PLUGIN_CODE}" MATCHES "^[A-Z][a-z0-9][a-z0-9][a-z0-9]$")
    message(FATAL_ERROR "DB_PLUGIN_CODE must be 4 ASCII chars starting with an uppercase letter followed by lowercase/digits (got '${DB_PLUGIN_CODE}')")
endif()

# ---------------------------------------------------------------------------------------------------------------------
add_subdirectory(external/JUCE)

configure_file(source/BuildInfo.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/BuildInfo.h" @ONLY)

# JUCE configuration shared by every target that compiles JUCE modules. Must be identical everywhere.
set(DRUMBLEND_JUCE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    # JUCE 9 bundles libwebp in juce_graphics; we never load WebP images, and it is 10 extra C files per target.
    JUCE_USE_WEBP=0
    # Import reads WAV/AIFF/FLAC only (SPEC IMP-07): fewer decoders = less attack surface for untrusted files.
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_MP3AUDIOFORMAT=0
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0)

# ---------------------------------------------------------------------------------------------------------------------
# Product code is split into INTERFACE libraries, so every consumer compiles it with its own JUCE context
# (DECISIONS D-0002):
#   drumblend_library  library model, analysis DSP, import pipeline   -> plug-in, tests, drumblend-import CLI
#   drumblend_core     processor, editor, parameters (+ library)      -> plug-in, tests
set(DRUMBLEND_LIBRARY_SOURCES
    source/library/LibraryModel.cpp
    source/library/ManifestJson.cpp
    source/library/SafeNames.cpp
    source/library/LibraryRegistry.cpp
    source/dsp/AnalysisDsp.cpp
    source/dsp/LagEstimator.cpp
    source/dsp/OfflineResampler.cpp
    source/import/ImportTypes.cpp
    source/import/SourceScanner.cpp
    source/import/TokenPattern.cpp
    source/import/PatternDetector.cpp
    source/import/MicSetup.cpp
    source/import/LayerSetup.cpp
    source/import/ImportProfile.cpp
    source/import/ImportPlan.cpp
    source/import/HitAnalyzer.cpp
    source/import/ImportAnalysis.cpp
    source/import/LibraryWriter.cpp
    source/import/ImportReport.cpp
    source/import/Importer.cpp
    source/import/ImportSession.cpp
    source/import/DemoLibrary.cpp)

add_library(drumblend_library INTERFACE)
target_sources(drumblend_library INTERFACE ${DRUMBLEND_LIBRARY_SOURCES})
target_include_directories(drumblend_library INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/source"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(drumblend_library INTERFACE ${DRUMBLEND_JUCE_DEFINITIONS})
target_link_libraries(drumblend_library INTERFACE
    juce::juce_audio_formats
    juce::juce_cryptography
    juce::juce_graphics)

set(DRUMBLEND_CORE_SOURCES
    source/PluginProcessor.cpp
    source/PluginEditor.cpp
    source/state/Parameters.cpp
    source/state/KitManager.cpp
    source/state/MemoryManager.cpp
    source/state/BlendCommands.cpp
    source/state/Settings.cpp
    source/state/PreviewService.cpp
    source/state/Migration.cpp
    source/state/UndoHistory.cpp
    source/state/Presets.cpp
    source/engine/Blend.cpp
    source/engine/PhaseAnalysis.cpp
    source/engine/SoundData.cpp
    source/engine/Interpolator.cpp
    source/engine/Velocity.cpp
    source/engine/KitSnapshot.cpp
    source/engine/Voice.cpp
    source/engine/Mixer.cpp
    source/engine/Metering.cpp
    source/engine/DrumEngine.cpp
    source/engine/Preview.cpp
    source/gui/Theme.cpp
    source/gui/LookAndFeel.cpp
    source/gui/Controls.cpp
    source/gui/Meters.cpp
    source/gui/BlendPadMath.cpp
    source/gui/EditorContext.cpp
    source/gui/Header.cpp
    source/gui/PadGrid.cpp
    source/gui/VelocityMap.cpp
    source/gui/MicBlendPanel.cpp
    source/gui/KitView.cpp
    source/gui/MixerView.cpp
    source/gui/AlignView.cpp
    source/gui/BrowserView.cpp
    source/gui/SettingsPanel.cpp
    source/gui/Dialogs.cpp
    source/gui/ImportWizard.cpp
    source/gui/WizardPages.cpp)

juce_add_binary_data(drumblend_assets
    HEADER_NAME DrumBlendAssets.h
    NAMESPACE assets
    SOURCES
        resources/fonts/InterRegular.ttf
        resources/fonts/InterSemiBold.ttf
        resources/fonts/InterBold.ttf
        resources/fonts/JetBrainsMonoRegular.ttf
        resources/fonts/JetBrainsMonoSemiBold.ttf)
set_target_properties(drumblend_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(drumblend_core INTERFACE)
target_sources(drumblend_core INTERFACE ${DRUMBLEND_CORE_SOURCES})
target_link_libraries(drumblend_core INTERFACE
    drumblend_library
    drumblend_assets
    juce::juce_audio_utils
    juce::juce_dsp)

# Warnings as errors for our own sources only, not for JUCE (SPEC BLD-02).
function(drumblend_strict_warnings)
    foreach(src IN LISTS ARGN)
        if(MSVC)
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "/WX;/external:anglebrackets;/external:W0")
        else()
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "-Werror")
        endif()
    endforeach()
endfunction()

# ---------------------------------------------------------------------------------------------------------------------
# The plug-in (VST3 + AU + Standalone). AU is only built on macOS; JUCE skips it elsewhere.
if(DRUMBLEND_VST3_COPY_DIR)
    set_property(DIRECTORY PROPERTY JUCE_VST3_COPY_DIR "${DRUMBLEND_VST3_COPY_DIR}")
endif()

juce_add_plugin(DrumBlend
    VERSION                     ${PROJECT_VERSION}
    COMPANY_NAME                "${DB_COMPANY_NAME}"
    PRODUCT_NAME                "${DB_PRODUCT_NAME}"
    BUNDLE_ID                   "${DB_BUNDLE_ID}"
    DESCRIPTION                 "Multi-mic drum sampler"
    PLUGIN_MANUFACTURER_CODE    ${DB_MANUFACTURER_CODE}
    PLUGIN_CODE                 ${DB_PLUGIN_CODE}
    FORMATS                     AU VST3 Standalone
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES             Instrument Drum
    AU_MAIN_TYPE                kAudioUnitType_MusicDevice
    HARDENED_RUNTIME_ENABLED    TRUE
    COPY_PLUGIN_AFTER_BUILD     ${DRUMBLEND_COPY_PLUGIN})

target_sources(DrumBlend PRIVATE source/PluginEntry.cpp)
target_compile_definitions(DrumBlend PUBLIC ${DRUMBLEND_JUCE_DEFINITIONS})
target_link_libraries(DrumBlend
    PRIVATE
        drumblend_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(DRUMBLEND_LTO)
    target_link_libraries(DrumBlend PUBLIC juce::juce_recommended_lto_flags)
endif()

drumblend_strict_warnings(${DRUMBLEND_LIBRARY_SOURCES} ${DRUMBLEND_CORE_SOURCES} source/PluginEntry.cpp)

# ---------------------------------------------------------------------------------------------------------------------
# drumblend-import: command-line import (SPEC IMP-15). Power users, batch imports, and our own CI.
juce_add_console_app(drumblend-import PRODUCT_NAME "drumblend-import")
target_sources(drumblend-import PRIVATE tools/drumblend-import/Main.cpp)
target_compile_definitions(drumblend-import PRIVATE ${DRUMBLEND_JUCE_DEFINITIONS})
target_link_libraries(drumblend-import
    PRIVATE
        drumblend_library
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
drumblend_strict_warnings(tools/drumblend-import/Main.cpp)

# ---------------------------------------------------------------------------------------------------------------------
if(DRUMBLEND_BUILD_TESTS)
    add_subdirectory(external/Catch2)

    set(DRUMBLEND_TEST_SOURCES
        tests/JuceTestEnvironment.cpp
        tests/ParametersTests.cpp
        tests/ProcessorTests.cpp
        tests/ManifestTests.cpp
        tests/DspTests.cpp
        tests/MappingTests.cpp
        tests/ImportTests.cpp
        tests/EngineTests.cpp
        tests/BlendTests.cpp
        tests/PhaseTests.cpp
        tests/MixerTests.cpp
        tests/GuiTests.cpp
        tests/PreviewTests.cpp
        tests/StateTests.cpp
        tests/LibraryTests.cpp
        tests/MemoryTests.cpp
        tests/AllocationCounter.cpp)

    juce_add_console_app(DrumBlendTests PRODUCT_NAME "DrumBlendTests")
    target_sources(DrumBlendTests PRIVATE ${DRUMBLEND_TEST_SOURCES})
    target_compile_definitions(DrumBlendTests PRIVATE ${DRUMBLEND_JUCE_DEFINITIONS}
        DRUMBLEND_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    target_link_libraries(DrumBlendTests
        PRIVATE
            drumblend_core
            Catch2::Catch2WithMain
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    drumblend_strict_warnings(${DRUMBLEND_TEST_SOURCES})

    enable_testing()
    include("${CMAKE_CURRENT_SOURCE_DIR}/external/Catch2/extras/Catch.cmake")
    catch_discover_tests(DrumBlendTests DISCOVERY_MODE PRE_TEST)
endif()
