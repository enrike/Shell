#!/bin/bash
# ixi audio — build the app's tests with ThreadSanitizer and run them (Linux).
# Usage: [CMAKE_ARGS="-DSLICER_BUILD_TESTS=ON"] scripts/tsan-build.sh <source dir> <build dir> <test target> [args...]
# e.g.   CMAKE_ARGS=-DSLICER_BUILD_TESTS=ON scripts/tsan-build.sh . build-tsan SlicerTest build-tsan/test-output
# Reports go to <build dir>/tsan.log.<pid>; "0 reports" is the goal. Races in the editor + host
# thread test are real bugs (see snippets/TimedMessageLock.h).
set -e
SRC=$1; BUILD=$2; BIN=$3; shift 3
F="-fsanitize=thread"
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF \
      -DCMAKE_CXX_FLAGS="$F -O1" -DCMAKE_C_FLAGS="$F" -DCMAKE_EXE_LINKER_FLAGS="$F" -DCMAKE_SHARED_LINKER_FLAGS="$F" $CMAKE_ARGS
cmake --build "$BUILD" --target "$BIN" --parallel
rm -f "$BUILD"/tsan.log.*
TSAN_OPTIONS="log_path=$BUILD/tsan.log report_signal_unsafe=0" \
    xvfb-run -a sh -c "openbox >/dev/null 2>&1 & sleep 1; $BUILD/$BIN $*" || true
echo "ThreadSanitizer reports: $(cat "$BUILD"/tsan.log.* 2>/dev/null | grep -c 'WARNING: ThreadSanitizer')"
cat "$BUILD"/tsan.log.* 2>/dev/null | grep '^SUMMARY' | sort | uniq -c | sort -rn | head -20
