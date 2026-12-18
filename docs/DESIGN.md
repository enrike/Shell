# Shell — app structure (proposal, 2026-12-17)

How the original's shapes, sequence and sound process (`docs/ORIGINAL.md`) fit in the common ixi app template
(ixi-juce-guide). Decisions already taken are in `docs/DECISIONS.md`; this proposal waits for the owner's OK.

## 1. Project

- Same skeleton as StockSynth / Lauki: `CMakeLists.txt` (JUCE 9.0.6 FetchContent, C++17, Standalone + VST3 + LV2,
  AU on macOS, `JUCE_JACK=1` on Linux, static MSVC runtime), `plugin/Source/` (`dsp/`, `ui/`, `ixi/` copied from the
  guide's templates), `plugin/Resources/` (ixi logo), `plugin/tests/`, `packaging/`, `scripts/`, `docs/`,
  `.github/workflows/build.yml` from the guide.
- `PRODUCT_NAME "Shell"`, `BUNDLE_ID net.ixi-audio.shell`, `PLUGIN_CODE Shel`,
  `LV2URI https://www.ixi-audio.net/plugins/shell`, `project(Shell VERSION 0.1.0)`.
- **Plugin type (decision 17): audio effect.** Shell records its input, so it goes on a track (or a bus fed by a
  send) like an effect: stereo in, stereo out, VST3 "Fx", LV2 effect, AU **`aumf`** (music effect: an effect that
  can also receive MIDI, so a MIDI pedal to start sampling can be added later without changing the plugin type).
  MIDI input declared and unused in v0.1.0. The input is never sent to the output (as the original): what you hear
  is the loops. The Standalone opens the audio input and keeps it unmuted (guide §4).
- License GPL-3.0-or-later. Demo sounds (decision 18) in `plugin/tests/data/` for tests, screenshots and the
  example session; nothing embedded in the binary.

## 2. Field and objects

- **The field is the whole usable space of the window** (guide §3). Positions normalised 0–1; sizes in units of the
  field's height (600 = the original stage height).
- **Eight shapes**, fixed, as the original (decision 2; configurable maybe later). A shape is drawn as the original: its quad scaled
  down plus the "tail" from the middle of the left edge to vertex 1, 1.5 px lines in its colour (black, red, green,
  blue, grey, orange, sea green, violet), **32 units** wide (the original's 24 px, a little larger). Muted: faint
  (25 %). Locked: a small padlock. Selected: the guide's selection frame. While its buffer records: the original's
  green frame, and a green line from its slot to the shape for 200 ms when the recording starts. Trigger feedback
  (guide): a ring when its buffer starts a new recording.
- **Sequence bar, identical to the original** (decision 3): a strip at the top of the field, drawn over it. On the
  left `sample →` (click = sampling on / off, red while on) and `120 bpm` (drag up / down to change the BPM, as the
  original); then the eight slots: 13-unit grey squares, each dragged vertically inside a band of 105 units
  (the original's y 35…140 of 600), the lower the longer, **1–12 beats** (`integer ((y − top) × 0.1 + 1)`, as the
  original's drag), the number of beats above it; right-click = slot off (30 %) / on; the slot that has just
  recorded turns green. Sizes in units of the field's height, so it keeps the original's proportions; the whole
  strip is **centred horizontally** at the top of the field (owner, 2026-12-17) and stays centred when the window is
  resized.
- **y → pitch** (owner, 2026-12-18; first built on x): semitones, linear from Pitch Range min (bottom) to max (top),
  default ±12 st; the guide's Grid (Off / Cents / Scale / Harmonic) and guides drawn as in Lauki. Pitch off → 0 st
  (fixes §6.8).
- **x → pan**: a balance that keeps the stereo image (both channels in the middle, the far side fades out).
- **Volume = size**: each shape has a volume 0–1 (`gain = v³`), drawn as its size (0.4–1.15 × 32 units); mouse
  wheel over a shape (over a selected one: every selected shape) or the SHAPE card's Volume slider.
- **Playhead**: a line under each shape, grey, red up to the play position in its region.
- **Movement paths** (original §2.3): a shape's movement or its vertices' movement can be recorded and is replayed
  in a loop, in real time (positions with time stamps, interpolated), **on the audio thread** (guide §6), so they
  play with the editor closed and offline; the UI reads the positions back to draw them.

## 3. Engine (`dsp/ShellEngine`, no JUCE GUI, audio thread)

- **Clock**: beats at the BPM (30–300, default 120). As a plugin with **Sync to host** on (default when the host
  gives a tempo): tempo and beat position from the host, the sampler's slots start on the host's beats, Play follows
  the host's transport (guide §6, the LV2 beat counting included).
- **Buffers**: 8 **stereo** buffers. Memory is never allocated on the audio thread: buffers are prepared on the
  message thread (size = the slot's length at the current BPM, or an imported file) and handed over with the
  guide's `AudioBridge`; the old one is freed on the message thread.
- **Sampler** (original §3.3, bugs fixed): Sampling on → slot 1 starts on the next beat; slot n records as many beats
  as it is long into **buffer n** (fixes §6.6), then slot n+1, round the eight, overwriting, until Sampling off (the slot
  being recorded finishes). Slots that are off and locked buffers are skipped without taking time. Writing is in
  place, so a buffer keeps looping while it is recorded (decision 14) and the new sound is heard as the write head
  passes. Changing a slot's length or the BPM affects the **next** recording of that buffer only; imported sounds
  keep their own length (fixes §6.1, §6.4, §6.5). Input source and **Start at** threshold as the guide's SAMPLING
  card (Input 1, Input 2, Input 1+2 stereo, Shell output, Input + Shell output).
- **Players**: each buffer loops over its **Region** (start / end as fractions of the buffer, so a re-recording
  keeps it: fixes §6.7) at `rate = 2^(semitones / 12) × fileRate / outputRate`, forward or reversed, cubic
  Hermite interpolation (as Lauki), rate and gain smoothed (no zipper noise), 5 ms crossfade at the loop point.
- **Effects per buffer** (decision 8, the original's chain `0.5 × tremolo(x + flanger(x))`, normalised so the
  untouched square gives the dry signal at unity): flanger = interpolated delay line (2 s max) with feedback,
  `delay = 0.15 × 2H + 0.15 × 3H × cos(2π × 0.15 × 3V × t)` ms, feedback `2V / 200`, wet level `4H / 200`, 100 ms
  glides as the original; tremolo = `s × (1 + depth × cos(2π × 0.1 × 1H × t)) / (1 + depth)`, depth `1V / 200`.
  Vertex values in units of the 200 px edit square, as the original. Effects off → dry.
- **Master**: Σ of the eight buffers × 0.5 → master Vol (dB, −60…+6, as the other apps) → stereo out; L/R peak
  meters; **Rec WAV** (guide).

## 4. Model (`Model`, message thread)

- Shapes: position, quad, mute, reverse, lock, region, movement path and vertex paths; selection (click, Shift +
  click, box selection, Ctrl/Cmd + A — it sets, not toggles: fixes §6.15), group drag clamped to the field (fixes
  §6.14), arrows (Shift × 5) clamped too.
- Sequence: 8 slots (1–12 beats, on / off), BPM, sync.
- Import a file into the selected shapes' buffers (guide: several selected all take it); copy one buffer to
  another (context menu); clear all buffers.
- SAMPLING (Lauki's `SampleRecorder` adapted: no file per recording, no one-minute limit), sessions
  (`SessionStore` template), toasts.

## 5. UI

- **Top bar** (template): Shell + version + ixi logo link; **Play / Stop** (Space): starts / stops the loops and
  the clock (stopping also stops sampling); master box (badge "REC 3/8" while sampling, L/R meters, Vol); Rec WAV;
  Help; Hide Panel.
- **Field**: background colour, guides (G: the pitch grid, vertical lines), the 8 shapes; hover tooltip
  (shape n, pitch in st, volume in dB, buffer length).
- **Side panel cards**:
  1. **SHAPE** — the selected shape (the original's edit area): eight coloured buttons to pick a shape (the
     original's dock, for shapes that move); the **quad editor** (a square as wide as the card, vertex numbers;
     drag a vertex, drag inside to move the four, double-click = reset, right-click a vertex = vertex menu); the
     eight values in mono (`1H 24  1V 33 …`); Mute / Reverse / Lock toggles; `Import sound` and `Reset shape` /
     `Random shape`; the guide's **Region (Start / End)** of its buffer.
  2. **SAMPLING** — the guide's card adapted: source, mini meter, Start at, badge READY / WAITING / ● REC slot n,
     `● Sample (R)` / `■ Stop (R)`; `Clear all buffers` (ConfirmButton).
  3. **SETTINGS & SESSIONS** — Session rows; Pitch Range + Grid; Background | Hide Guides (G); Effects on / off,
     Pitch on / off, Sync to host on / off.
- **Mouse** (decisions 11–13): click a shape = select and show it in SHAPE (Shift adds); drag = move (the
  group); **Shift + drag** = keep to the main direction (horizontal or vertical); **Alt + drag** = record the
  movement (also on a vertex in the quad editor); double-click = reset its quad; right-click = shape menu (mute,
  reverse, import sound, copy sound to → shape n, lock, snap to pitch 0, stop movement, stop vertex paths, reset
  shape, random shape — stop all shapes, random places); drag on empty space = box selection.
- **Keys**: Space play / stop · R sampling · arrows move the selection (Shift × 5) · Ctrl/Cmd + A select all ·
  G guides · H / ? help · Esc closes the help, otherwise stops all movement paths · 1–8 select shape n.
  (Changes from the original: Space was sampling; R + drag, H / V + drag and C + click are replaced by Alt + drag,
  Shift + drag and the context menu.)

## 6. Host parameters (APVTS, automatable)

play, sampling, master Vol, BPM, sync to host, pitch min, pitch max, grid, scale, pitch on / off, effects on / off.
Shape positions, quads, paths, regions and slots are **state, not parameters** (guide §6: they move by themselves).

## 7. Sessions and state

- Guide §5: JSON with `"app": "Shell"`, schema version, settings, the 8 shapes (position, quad, mute, reverse, lock,
  region, paths), the sequence, and the 8 buffers by file path. Name `shell-<date>.json`.
- **Buffers on disk** (decision 5): on Save, every buffer that only exists in memory (recorded, or copied) is written
  next to the session as `<session>-buffer<n>.wav` (32-bit float stereo); imported files are referenced by their
  path. Loading reads them back (missing ones reported in a toast).
- **Plugin state** (DAW project, standalone reopen): same JSON; buffers that only exist in memory are written in the
  background to `~/Music/Shell/state/<instance id>/buffer<n>.wav` (rewritten only when changed) and referenced
  from the state, so a DAW project or the standalone reopens with its loops.
- `new session` empties the buffers and puts the shapes at random places with square quads (as the original's
  start); `reset to default` resets the settings and keeps buffers and shapes.

## 8. Guide checklist (§12)

| Item | In Shell |
|---|---|
| Working rules, CI on demand | yes |
| Project setup, version in the UI | yes; audio effect (§1) |
| One look, top bar, panel cards, toasts, Sure?, Help | yes |
| Field = whole window, normalised positions | yes |
| Keyboard | Space play / stop, R sampling, G, Esc, arrows, Ctrl/Cmd+A, Shift + click, box selection, right-click menu; Del does nothing (fixed shapes) |
| Trigger feedback | a ring when a buffer starts recording |
| Selection mark | yes |
| Sample menu and library row | **no**: there is no library; each shape has its own buffer (import into the selected shapes) |
| Several selected items take a new sound | yes (import) |
| Region (Start / End) | yes, one per shape, in the SHAPE card |
| Pitch grid | yes, as Lauki (pitch on the vertical) |
| SETTINGS & SESSIONS | yes |
| Sessions | yes, with the buffers written as WAV next to the session |
| Standalone, JACK | yes |
| Motion on the audio thread, no allocations, fades | yes |
| SAMPLING card | **adapted**: it is the app's core (round the eight buffers, beat-synced), recordings in memory, no time limit |
| TimedMessageLock | yes |
| MIDI | declared, unused in v0.1.0 |
| Tests, packaging, README | yes |

## 9. Tests

- Engine at 44.1 / 48 / 96 kHz: pitch from x (+12 st plays twice as fast), gain law, loop over the region,
  reverse, the sampler (slot n records its length in beats into buffer n, round the eight, skips locked / off, a re-recording
  keeps the region), slot timing in samples at several BPMs and with a host play head (tempo change), flanger and
  tremolo parameters from the quad (untouched square = dry at unity), paths replayed at the right speed, same
  output whatever the block size, no allocation on the audio thread.
- Plugin: processor + editor, sessions round trip with buffers written and read back, state, mouse and keys.
- Host: VST3 and LV2 binaries in a JUCE host (guide template); pluginval in CI.

## 10. Order of work (v0.1.0, branch `first-version`)

1. Skeleton from the templates + empty editor; build here (also with g++-11).
2. Engine + tests (clock, buffers, players, effects, sampler).
3. Model + field + SHAPE card (shapes, quad editor, paths).
4. Sequence bar, SAMPLING, SETTINGS & SESSIONS, help.
5. Screenshot, README, STATUS; the owner tries the Linux build ("sube").
