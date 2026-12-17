#!/bin/bash
# ixi audio — run a test binary that opens JUCE desktop windows under Xvfb (CI and sessions).
# JUCE windows need a window manager there, or X fails with "BadAtom (X_ChangeProperty)".
# Usage: scripts/run-gui-tests.sh <binary> [args...]      (needs: xvfb openbox)
exec xvfb-run -a sh -c 'openbox >/dev/null 2>&1 & sleep 1; exec "$0" "$@"' "$@"
