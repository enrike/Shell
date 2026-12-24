#!/bin/bash
# ixi audio — checks the full screen of the Linux Standalone (guide §3), headless, with a fake desktop panel (red, 44 px).
# Usage: scripts/full-screen-check.sh <kwin|openbox> <standalone binary> <window name> <out dir>
# (needs: xvfb xdotool x11-utils imagemagick dbus-x11 python3-xlib, and kwin-x11 or openbox)
# Prints the window's position, size and state after every step: "full" must be the whole 1920x1080 display, "back" the size
# before it, and the position saved in the settings the one of the normal window. Look at <out dir>/full.png too: no panel in it.
if [ -z "$FSC_INNER" ]; then
    mkdir -p "$4"
    exec env FSC_INNER=1 xvfb-run -a -s "-screen 0 1920x1080x24" dbus-run-session -- "$BASH" "$0" "$1" "$(realpath "$2")" "$3" "$(realpath "$4")"
fi
WM=$1 APP=$2 NAME=$3 OUT=$4
export HOME=$(mktemp -d) XDG_RUNTIME_DIR=$(mktemp -d)
if [ "$WM" = kwin ]; then kwin_x11 --replace >/dev/null 2>&1 & else openbox >/dev/null 2>&1 & fi
WMPID=$!
sleep 3
python3 - <<'PY' &
from Xlib import Xatom, display
import time
d = display.Display(); s = d.screen(); W, H = s.width_in_pixels, s.height_in_pixels; a = d.intern_atom
w = s.root.create_window(0, H - 44, W, 44, 0, s.root_depth, background_pixel=0xff0000)
w.change_property(a('_NET_WM_WINDOW_TYPE'), Xatom.ATOM, 32, [a('_NET_WM_WINDOW_TYPE_DOCK')])
w.change_property(a('_NET_WM_STRUT_PARTIAL'), Xatom.CARDINAL, 32, [0, 0, 0, 44, 0, 0, 0, 0, 0, 0, 0, W])
w.set_wm_normal_hints(flags=1 | 4, x=0, y=H - 44); w.map(); d.sync(); w.configure(x=0, y=H - 44); d.sync()
while True: time.sleep(1)
PY
PANEL=$!
sleep 1
"$APP" >"$OUT/app.log" 2>&1 & A=$!
trap 'kill $A $PANEL $WMPID 2>/dev/null' EXIT
sleep 5
W=$(xdotool search --name "^$NAME\$" | tail -1)
[ -n "$W" ] || { echo "no window called $NAME"; exit 1; }
state() { eval "$(xdotool getwindowgeometry --shell "$W")"
          printf '%-22s %s,%s %sx%s %s\n' "$1" "$X" "$Y" "$WIDTH" "$HEIGHT" "$(xprop -id "$W" _NET_WM_STATE | grep -o FULLSCREEN)"; }
key()   { xdotool key "$1"; sleep 1.2; }
maximise() { eval "$(xdotool getwindowgeometry --shell "$W")"; xdotool mousemove $((X + WIDTH - 38)) $((Y + 14)) click 1; sleep 1.5; }
xdotool mousemove 700 700 click 1; sleep 0.5
state start
key v;      state "V: full";   import -window root "$OUT/full.png"
key Escape; state "Esc: back"
key F11;    state "F11: full"; key F11; state "F11: back"
xdotool keydown v; sleep 1.5; xdotool keyup v; sleep 0.8; state "V held: full"; key v; state "V: back"
maximise;   state maximised
key v;      state "V: full";   key Escape; state "Esc: back, maximised"
maximise;   state restored
key v;      state "V: full, closing"
xdotool key alt+F4; sleep 2.5
kill -0 $A 2>/dev/null && echo "still running after Alt+F4"
grep -rhoE 'name="window[XY]" val="[^"]*"' "$HOME/.config" | tr '\n' ' '; echo
