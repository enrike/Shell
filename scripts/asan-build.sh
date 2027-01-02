#!/bin/bash
# ixi audio — build the tests with AddressSanitizer + UndefinedBehaviorSanitizer and run them (Linux, needs xvfb
# and openbox). From the guide's template (GrainBox), with WireSampler's targets.
# Usage: scripts/asan-build.sh [build dir]      (default: build-asan; a first build takes a while)
# Any ASan / UBSan report stops the test binary with an error, so "ALL OK" from every test is the goal.
#
# JUCE 9.0.6's LV2 *host* (used only by the host test, not by the plugin) reads an uninitialised bool
# (juce_LV2PluginFormat.cpp, ConfiguredEditorComponent::resizingSelf) when it opens an LV2 editor: the host test's
# copy of juce_audio_processors.cpp is compiled again without the bool check, the plugin keeps every check.
# The only C files are JUCE's bundled third-party libraries (libjpeg, libpng, ...): libjpeg's forward DCT shifts
# negative values left (jfdctint.c, harmless there, reached when the background image is written as JPEG), so the C
# files are built without UBSan's shift check; every C++ file keeps it.
set -e -o pipefail   # a test that fails ends the script with an error, also through tail
SRC=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${1:-build-asan}
F="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined"
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF \
      -DCMAKE_CXX_FLAGS="$F -O1" -DCMAKE_C_FLAGS="$F -fno-sanitize=shift" -DCMAKE_EXE_LINKER_FLAGS="$F" -DCMAKE_SHARED_LINKER_FLAGS="$F" \
      -DCMAKE_MODULE_LINKER_FLAGS="$F" $CMAKE_ARGS
cmake --build "$BUILD" --target shell_engine_tests shell_plugin_tests shell_host_tests
cd "$BUILD"
HOST=shell_host_tests_artefacts/RelWithDebInfo/shell_host_tests
eval "$(ninja -t commands $HOST | grep -E '^/usr/bin/c\+\+ .*shell_host_tests.dir.*juce_audio_processors\.cpp\.o ' | head -1) -fno-sanitize=bool"
eval "$(ninja -t commands $HOST | tail -1)"
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ASAN_OPTIONS=detect_leaks=1
for r in 44100 48000 96000; do ./shell_engine_tests $r | tail -1; done
"$SRC"/scripts/run-gui-tests.sh ./shell_plugin_tests_artefacts/RelWithDebInfo/shell_plugin_tests | tail -1
"$SRC"/scripts/run-gui-tests.sh ./$HOST WireSampler_artefacts/RelWithDebInfo/VST3/WireSampler.vst3 \
    WireSampler_artefacts/RelWithDebInfo/LV2/WireSampler.lv2 | tail -1
