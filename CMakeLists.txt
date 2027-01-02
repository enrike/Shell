# WireSampler — ixi audio. SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.22)

# macOS: minimum version (CI builds a universal binary with -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
# Windows: static C++ runtime (no Visual C++ redistributable needed)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(WireSampler VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE 9.0.6 (AGPLv3 for open-source projects, compatible with WireSampler's GPLv3).
# A local checkout: -DJUCE_DIR=/path/to/JUCE, otherwise it is downloaded.
set(JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (optional)")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.6
        GIT_SHALLOW    ON)
    FetchContent_MakeAvailable(JUCE)
endif()

# Formats: Standalone + VST3 + LV2, AU on macOS (as Lauki; ixi-juce-guide §2).
set(SHELL_FORMATS Standalone VST3 LV2)
if(APPLE)
    list(APPEND SHELL_FORMATS AU)
endif()

juce_add_plugin(WireSampler
    PRODUCT_NAME                 "WireSampler"
    COMPANY_NAME                 "ixi audio"
    COMPANY_WEBSITE              "https://www.ixi-audio.net"
    BUNDLE_ID                    "net.ixi-audio.wiresampler"
    PLUGIN_MANUFACTURER_CODE     Ixia
    PLUGIN_CODE                  Wsam
    FORMATS                      ${SHELL_FORMATS}
    IS_SYNTH                     FALSE    # an audio effect: it records its input (docs/DESIGN.md §1)
    NEEDS_MIDI_INPUT             TRUE     # declared, unused in v0.1.0 (a MIDI pedal may start sampling later)
    NEEDS_MIDI_OUTPUT            FALSE
    IS_MIDI_EFFECT               FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS  TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE    # the sampler records the audio input (Standalone on macOS)
    MICROPHONE_PERMISSION_TEXT   "WireSampler records the audio input into its loops when you sample."
    VST3_CATEGORIES              Fx Sampler
    AU_MAIN_TYPE                 kAudioUnitType_MusicEffect
    LV2URI                       "https://www.ixi-audio.net/plugins/wiresampler"
    COPY_PLUGIN_AFTER_BUILD      FALSE)

juce_generate_juce_header(WireSampler)

set(SHELL_SOURCES
    plugin/Source/dsp/ShellEngine.cpp
    plugin/Source/Model.cpp
    plugin/Source/PluginProcessor.cpp
    plugin/Source/PluginEditor.cpp
    plugin/Source/ui/TopBar.cpp
    plugin/Source/ui/FieldComponent.cpp
    plugin/Source/ui/InspectorComponent.cpp
    plugin/Source/ui/HelpOverlay.cpp
    plugin/Source/ixi/standalone/FullScreen.cpp)
# own Standalone app (Options menu = Audio/MIDI Settings only); compiles to nothing outside the Standalone
target_sources(WireSampler PRIVATE ${SHELL_SOURCES} plugin/Source/StandaloneApp.cpp)
target_include_directories(WireSampler PRIVATE plugin/Source)

juce_add_binary_data(ShellAssets SOURCES plugin/Resources/ixi_logo.png
    # the original's eight sounds, for the first time it is opened (guide section 4)
    plugin/Resources/sounds/newset0_0.flac plugin/Resources/sounds/newset0_1.flac
    plugin/Resources/sounds/newset0_2.flac plugin/Resources/sounds/newset0_3.flac
    plugin/Resources/sounds/newset0_4.flac plugin/Resources/sounds/newset0_5.flac
    plugin/Resources/sounds/newset0_6.flac plugin/Resources/sounds/newset0_7.flac
    "presets/1 Calm.json" "presets/2 Rhythm.json" "presets/3 Melody.json" "presets/4 Extreme.json")

# scripts/asan-build.sh: JUCE's FLAC decoder shifts negative values left (harmless), and the sounds inside are FLAC:
# only that file goes without UBSan's shift check (guide, asan-build.sh)
if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=[^ ]*undefined")
    get_target_property(SHELL_JUCE_FORMATS juce::juce_audio_formats INTERFACE_SOURCES)
    list(FILTER SHELL_JUCE_FORMATS INCLUDE REGEX "juce_audio_formats\\.cpp$")
    set_source_files_properties(${SHELL_JUCE_FORMATS} PROPERTIES COMPILE_OPTIONS -fno-sanitize=shift)
endif()

set(SHELL_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_REPORT_APP_USAGE=0
    SHELL_VERSION="${PROJECT_VERSION}")   # shown next to the title (same as the tag, see CLAUDE.md)
target_compile_definitions(WireSampler PUBLIC ${SHELL_DEFINITIONS} JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
# Linux Standalone: JACK as well as ALSA (ixi-juce-guide §4). JUCE loads libjack at run time.
if(UNIX AND NOT APPLE)
    target_compile_definitions(WireSampler PUBLIC JUCE_JACK=1)
endif()

target_link_libraries(WireSampler
    PRIVATE
        ShellAssets
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(MSVC)
    target_compile_options(WireSampler PRIVATE /utf-8)
endif()

# ---------------------------------------------------------------------------
# Tests (ctest; the GUI ones need an X server on Linux: xvfb-run + openbox, see scripts/run-gui-tests.sh)
# ---------------------------------------------------------------------------
option(SHELL_BUILD_TESTS "Build the tests" ON)
if(SHELL_BUILD_TESTS)
    enable_testing()

    # Engine tests: the pure DSP (no JUCE), at 44.1 / 48 / 96 kHz
    add_executable(shell_engine_tests plugin/tests/engine_tests.cpp plugin/Source/dsp/ShellEngine.cpp)
    target_include_directories(shell_engine_tests PRIVATE plugin/Source)
    add_test(NAME engine_44k COMMAND shell_engine_tests 44100)
    add_test(NAME engine_48k COMMAND shell_engine_tests 48000)
    add_test(NAME engine_96k COMMAND shell_engine_tests 96000)

    # Plugin tests: the real processor + model + editor (inside a JUCEApplication)
    juce_add_gui_app(shell_plugin_tests PRODUCT_NAME "shell_plugin_tests")
    juce_generate_juce_header(shell_plugin_tests)
    target_sources(shell_plugin_tests PRIVATE plugin/tests/plugin_tests.cpp ${SHELL_SOURCES})
    target_include_directories(shell_plugin_tests PRIVATE plugin/Source)
    target_compile_definitions(shell_plugin_tests PRIVATE ${SHELL_DEFINITIONS}
        JUCE_STANDALONE_APPLICATION=1 JucePlugin_Name="WireSampler" JucePlugin_VersionString="${PROJECT_VERSION}"
        SHELL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/plugin/tests/data")
    target_link_libraries(shell_plugin_tests PRIVATE ShellAssets
        juce::juce_audio_utils juce::juce_audio_formats
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC AND CMAKE_BUILD_TYPE STREQUAL "Release")
        # a processor goes on the heap: Windows gives 1 MB of stack (guide section 10)
        set_source_files_properties(plugin/tests/plugin_tests.cpp PROPERTIES COMPILE_OPTIONS "-Werror=frame-larger-than=100000")
    endif()
    add_test(NAME plugin_tests COMMAND shell_plugin_tests)

    # Host tests: a JUCE host loads the built VST3 and LV2 binaries like a DAW
    juce_add_gui_app(shell_host_tests PRODUCT_NAME "shell_host_tests")
    target_sources(shell_host_tests PRIVATE plugin/tests/host_tests.cpp)
    target_compile_definitions(shell_host_tests PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        SHELL_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/plugin/tests/data")
    target_link_libraries(shell_host_tests PRIVATE
        juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics
        juce::juce_recommended_config_flags)
    add_dependencies(shell_host_tests WireSampler_VST3 WireSampler_LV2)
    add_test(NAME host_vst3_lv2 COMMAND shell_host_tests
        "$<GENEX_EVAL:$<TARGET_PROPERTY:WireSampler_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
        "$<GENEX_EVAL:$<TARGET_PROPERTY:WireSampler_LV2,JUCE_PLUGIN_ARTEFACT_FILE>>")
endif()
