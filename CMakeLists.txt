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
set(DRUMBLEND_VST3_COPY_DIR "" CACHE PATH
    "Optional VST3 destination for DRUMBLEND_COPY_PLUGIN, e.g. a user-writable folder the DAW scans")

# ---------------------------------------------------------------------------------------------------------------------
# Product identity. PLACEHOLDERS until branding is decided (SPEC Q11). Frozen forever once a build leaves the team
# (SPEC P-6): changing codes or bundle ID breaks every saved user session.
set(DB_COMPANY_NAME      "ClientCompany")
set(DB_PRODUCT_NAME      "DrumBlend")
set(DB_BUNDLE_ID         "com.clientcompany.drumblend")
set(DB_MANUFACTURER_CODE "Ccmp") # 4 chars, first upper-case, rest lower-case (AU/GarageBand rule)
set(DB_PLUGIN_CODE       "Dbld") # 4 chars, exactly one upper-case letter, first position

# ---------------------------------------------------------------------------------------------------------------------
add_subdirectory(external/JUCE)

configure_file(source/BuildInfo.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/BuildInfo.h" @ONLY)

# JUCE configuration shared by every target that compiles JUCE modules. Must be identical everywhere.
set(DRUMBLEND_JUCE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    # Import reads WAV/AIFF/FLAC only (SPEC IMP-07): fewer decoders = less attack surface for untrusted files.
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_MP3AUDIOFORMAT=0
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0)

# ---------------------------------------------------------------------------------------------------------------------
# drumblend_core: all product code that is independent of the plug-in format. Compiled into the plug-in, the unit
# tests and (later) the import CLI. INTERFACE so every consumer compiles it with its own JUCE context (DECISIONS D-0002).
set(DRUMBLEND_CORE_SOURCES
    source/PluginProcessor.cpp
    source/PluginEditor.cpp
    source/state/Parameters.cpp)

add_library(drumblend_core INTERFACE)
target_sources(drumblend_core INTERFACE ${DRUMBLEND_CORE_SOURCES})
target_include_directories(drumblend_core INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/source"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(drumblend_core INTERFACE ${DRUMBLEND_JUCE_DEFINITIONS})
target_link_libraries(drumblend_core INTERFACE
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
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

drumblend_strict_warnings(${DRUMBLEND_CORE_SOURCES} source/PluginEntry.cpp)

# ---------------------------------------------------------------------------------------------------------------------
if(DRUMBLEND_BUILD_TESTS)
    add_subdirectory(external/Catch2)

    set(DRUMBLEND_TEST_SOURCES
        tests/JuceTestEnvironment.cpp
        tests/ParametersTests.cpp
        tests/ProcessorTests.cpp)

    juce_add_console_app(DrumBlendTests PRODUCT_NAME "DrumBlendTests")
    target_sources(DrumBlendTests PRIVATE ${DRUMBLEND_TEST_SOURCES})
    target_compile_definitions(DrumBlendTests PRIVATE ${DRUMBLEND_JUCE_DEFINITIONS})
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
