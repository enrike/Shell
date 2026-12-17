#!/usr/bin/env bash
# ixi template (from Lauki) — screenshot of the Linux Standalone under Xvfb (no screen needed).
# Usage: screenshot.sh <path/to/Standalone/App> <out.png> [crop WxH+X+Y] [demo-home-dir]
#   demo-home-dir: a HOME with a prepared ~/.config/<App>.settings, so the app opens in a known state
#   (the real settings are not touched). Needs: Xvfb, xdotool, imagemagick (import, convert).
set -euo pipefail
app=$1; out=$2; crop=${3:-}; home=${4:-}
export DISPLAY=${DISPLAY:-:99}
if ! xdpyinfo >/dev/null 2>&1; then
    (Xvfb "$DISPLAY" -screen 0 1600x1200x24 &>/dev/null &)
    sleep 1
fi
if [ -n "$home" ]; then HOME=$home "$app" &>/dev/null & else "$app" &>/dev/null & fi
pid=$!
trap 'kill $pid 2>/dev/null || true' EXIT
win=""
for _ in $(seq 1 50); do                       # wait up to 10 s for the window
    win=$(xdotool search --pid "$pid" --onlyvisible 2>/dev/null | head -1 || true)
    [ -n "$win" ] && break
    sleep 0.2
done
[ -n "$win" ] || { echo "no window" >&2; exit 1; }
sleep 1.5                                      # let the first paint and timers settle
# drive the UI here if needed, e.g.: xdotool mousemove --window "$win" 200 300 click 1; sleep 0.3
import -window "$win" "$out"
[ -n "$crop" ] && convert "$out" -crop "$crop" +repage "$out"
echo "$out"
