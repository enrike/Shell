#!/bin/bash
# ixi audio — build the app's tests with ThreadSanitizer and run them (Linux).
# Usage: [CMAKE_ARGS="-DSLICER_BUILD_TESTS=ON"] scripts/tsan-build.sh <source dir> <build dir> <test target> [args...]
# e.g.   CMAKE_ARGS=-DSLICER_BUILD_TESTS=ON scripts/tsan-build.sh . build-tsan SlicerTest build-tsan/test-output
# Reports go to <build dir>/tsan.log.<pid>; "0 reports" and exit code 0 are the goal: it fails when there are reports,
# when the program fails, and when the program is not found (before Dec 2026 that also said "0 reports"). Races in the editor + host
# thread test are real bugs (see snippets/TimedMessageLock.h).
set -e
SRC=$1; BUILD=$2; BIN=$3; shift 3
F="-fsanitize=thread"
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF \
      -DCMAKE_CXX_FLAGS="$F -O1" -DCMAKE_C_FLAGS="$F" -DCMAKE_EXE_LINKER_FLAGS="$F" -DCMAKE_SHARED_LINKER_FLAGS="$F" $CMAKE_ARGS
cmake --build "$BUILD" --target "$BIN" --parallel
# juce_add_console_app puts the program in <target>_artefacts/<config>/, add_executable in the build directory
EXE=
for f in "$BUILD/${BIN}_artefacts/RelWithDebInfo/$BIN" "$BUILD/$BIN"; do
    if [ -f "$f" ] && [ -x "$f" ]; then EXE=$f; break; fi
done
if [ -z "$EXE" ]; then
    echo "ERROR: the program of target \"$BIN\" was not found in $BUILD: nothing was run." >&2
    exit 1
fi
rm -f "$BUILD"/tsan.log.*
echo "Running $EXE"
STATUS=0
TSAN_OPTIONS="log_path=$BUILD/tsan.log report_signal_unsafe=0" \
    xvfb-run -a sh -c 'openbox >/dev/null 2>&1 & sleep 1; exec "$0" "$@"' "$(realpath "$EXE")" "$@" || STATUS=$?
REPORTS=$(cat "$BUILD"/tsan.log.* 2>/dev/null | grep -c 'WARNING: ThreadSanitizer' || true)
echo "ThreadSanitizer reports: $REPORTS"
cat "$BUILD"/tsan.log.* 2>/dev/null | grep '^SUMMARY' | sort | uniq -c | sort -rn | head -20 || true
if [ "$STATUS" -ne 0 ]; then echo "The program ended with exit code $STATUS (66 = ThreadSanitizer reports; other: its own tests failed or it crashed)." >&2; fi
if [ "$REPORTS" -ne 0 ] && [ "$STATUS" -eq 0 ]; then STATUS=66; fi
exit "$STATUS"
