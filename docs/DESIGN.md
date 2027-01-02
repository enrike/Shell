# WireSampler — app structure (proposal, 2026-12-17)

How the original's shapes, sequence and sound process (`docs/ORIGINAL.md`) fit in the common ixi app template
(ixi-juce-guide). Decisions already taken are in `docs/DECISIONS.md`; this proposal waits for the owner's OK.

## 1. Project

- Same skeleton as StockSynth / Lauki: `CMakeLists.txt` (JUCE 9.0.6 FetchContent, C++17, Standalone + VST3 + LV2,
  AU on macOS, `JUCE_JACK=1` on Linux, static MSVC runtime), `plugin/Source/` (`dsp/`, `ui/`, `ixi/` copied from the
  guide's templates), `plugin/Resources/` (ixi logo), `plugin/tests/`, `packaging/`, `scripts/`, `docs/`,
  `.github/workflows/build.yml` from the guide.
- `PRODUCT_NAME "WireSampler"`, `BUNDLE_ID net.ixi-audio.wiresampler`, `PLUGIN_CODE Wsam`,
  `LV2URI https://www.ixi-audio.net/plugins/wiresampler`, `project(WireSampler VERSION 0.1.0)`.
- **Plugin type (decision 17): audio effect.** WireSampler records its input, so it goes on a track (or a bus fed by a
  send) like an effect: stereo in, stereo out, VST3 "Fx", LV2 effect, AU **`aumf`** (music effect: an effect that
  can also receive MIDI, so a MIDI pedal to start sampling can be added later without changing the plugin type).
  MIDI input declared and unused in v0.1.0. The input is never sent to the output (as the original): what you hear
  is the loops. The Standalone opens the audio input and keeps it unmuted (guide §4).
- License GPL-3.0-or-later. Demo sounds (decision 18) in `plugin/tests/data/` for tests, screenshots and the
  example session; nothing embedded in the binary.

## 2. Field and objects

- **The field is the whole usable space of the window** (guide §3). Positions normalised 0–1; sizes in units of the
  field's height (600 = the original stage height).
  Not more than a quarter of a shape goes out of it (owner, 2026-12-31): 0 and 1 are at a margin inside the field (`FieldComponent::stage`), and the pitch ruler and guides with them.
- **Eight shapes**, fixed, as the original (decision 2; configurable maybe later). A shape is drawn as a line from its starting point (the middle of the
  left edge) to its first point and on through the others, that close between themselves from three on: a figure with a tail, as the original's (owner; `drawShape`). In a faint box, its square, that is clicked and dragged;
  1.5 px lines in its colour (black, red, green,
  blue, grey, orange, sea green, violet), **32 units** wide (the original's 24 px, a little larger). Muted: faint
  (25 %). Protected (`lock`): a small umbrella. Selected: the guide's selection frame. While its buffer records: the original's
  green frame, and a green line from the slot to the shape for 200 ms, when a recording reaches it. Trigger feedback
  (guide): a ring at the same time.
- **Sequence bar, identical to the original** (decision 3): a strip at the top of the field, drawn over it. On the
  left `sample →` (click = sampling on / off, red while on) and `120 bpm` (drag up / down to change the BPM, as the
  original), with a dot that lights up on each beat while WireSampler plays (silent metronome; red while sampling); then the eight slots: 13-unit squares, grey outline on solid white (owner, 2026-12-29; an off slot too), each dragged vertically inside a band of 105 units
  (the original's y 35…140 of 600), the lower the longer, **1–12 beats** (`integer ((y − top) × 0.1 + 1)`, as the
  original's drag), the number of beats above it (while it records, the beats left, in red); right-click = slot off (30 %) / on. Under the tempo, `beat bar`:
  what the numbers count (owner, 2026-12-30; `Model::slotBars`, a bar = 4 beats; key `sequenceUnit`, only when "bar"). A recording starts on
  the next beat in both. The slot that has just
  recorded turns green. Sizes in units of the field's height, so it keeps the original's proportions; the whole
  strip is **centred horizontally** at the top of the field (owner, 2026-12-17) and stays centred when the window is
  resized.
- **y → pitch** (owner, 2026-12-18; first built on x): semitones, linear from Pitch Range min (bottom) to max (top),
  default ±12 st; the guide's Grid (Off / Cents / Scale / Harmonic) and guides drawn as in Lauki; a still shape is seen at its note (`Model::positionOf`, `noteHeight`; DECISIONS 2027-01-01). Pitch off → 0 st
  (fixes §6.8). Numbered pitch references (guide §3, 2026-12-22): at least three always in view, the step the
  widest of 12, 6, 3, 1, 0.5 or 0.1 st that leaves three inside the field 16 px from its edges
  (`pitchLabelStepCents` in `dsp/PitchGrid.h`): ±12 = -6 0 +6, a 1-semitone range = every 10 cents ("+4.5");
  in Off / Cents on a full line, in Scale / Harmonic on a short tick at the left.
- **Detune** (owner, 2026-12-29, as Lauki and Clinamen): each shape's `detune`, 0…1 st, drawn at random at every start and every
  pass of its loop (`ShellEngine::drawDetune`), after the grid. The new pitch comes in at the loop point: the end of the last pass
  fades out at its own. Pitch off: none. A pass then lasts a little more or less than its beats; with Detune at 0, exactly them.
- **Speed** (owner, 2026-12-29): each shape's `moveSpeed`, 0 (still) to 2, 1 as recorded, multiplies the time of its paths, on
  the field and of its vertices, not of its sound. The slider has ×1 in the middle. Absent in a session: 1.
- **x → pan**: a balance that keeps the stereo image (both channels in the middle, the far side fades out).
- **Volume = size**: each shape has a volume 0–1 (`gain = v³`), drawn as its size (0.4–1.15 × 32 units); mouse
  wheel over a shape (over a selected one: every selected shape) or the SHAPE card's Volume slider.
- **Playhead and oscilloscope**: a line under each shape, grey, red up to the play position in its region; while WireSampler plays it draws the
  last 25 ms of that shape (copies, fill and volume in, before pan and master; `Status::scope`, 11 kHz, from a rising zero). Straight when
  stopped or silent. Over the shape when there is no room under it (`playheadY`). 30 frames a second while a shape sounds, 60 while one moves, 15 otherwise.
- **Fill, rotation** (owner, second round of the review, 2026-12-18): a shape's **fill** (a colour with alpha, none by default) is drawn inside the shape (without points, its box); its **rotation** (0…360°, clockwise; the wheel goes on round; owner, 2026-12-31: 0 at the left, as the other sliders; an older session's −60 is 300)
  turns its points round its centre, clockwise (Copies, below) — Ctrl / Cmd + mouse wheel over a shape (over a selected
  one: every selected shape; Shift finer; 90° per wheel unit, the same share of the range as the volume wheel) or
  the SHAPE card's Rotation slider. The shape's box stays upright.
- **The points' window** (`QuadEditor`) (owner, 2026-12-30, as the original's edit area): it can be moved anywhere on the field by the strip at its top (owner, 2027-01-01; `Model::squareAt`, in the plugin state, not in sessions; double-click: back). At first: the shown shape's quad editor over the field at the top left, 200 of
  the 600 units and at most 320 px, right of the pitch ruler and clear of the sequence bar (`ShellEditor::placeSquare`); also in full
  screen. See-through: the field's colour at 55 %. Only while a shape is selected: a click on the background puts it away (owner). `Q` hides it for good, with a message that says how to bring it back (setting `squareVisible`, written only when hidden).
- **Hide Sequence (S)**: the bar is neither drawn nor clickable while hidden (nor the green line from a slot to its
  shape); sampling goes on. Saved with the look settings (`sequenceVisible`).
- **Edit Paths** (owner, 2026-12-30; `E`, `Model::editPaths`, not saved): the paths of the selected shapes over the shapes, in their colour, with handles (`PathEdit.h`). The
  points of a path keep their times, and its `id`, so the engine goes on from the same moment (`BufferPool::changeMovePath`).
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
- **Sampler** (original §3.3, bugs fixed): Sampling on → the first slot starts on the next beat and records as many beats
  as it is long, overwriting, then the next one, until Sampling off (the slot being recorded finishes). **Two rounds, independent**
  (owner, 2026-12-29, as the original): the slots that are on (`nextSlot`) and the shapes that are not locked (`nextShape`); each
  recording takes the next of each, so 8 slots can feed 1 buffer, or 2 slots the 8. The slot gives the length, without the
  original's gaps (§6.6). Skipped ones take no time. The model keeps at least one
  slot on and one shape unlocked (`setSlotOn`, `setLocks`, also when a session is read). **A slot records into memory**
  (owner, 2026-12-30: a blank buffer, `BufferSlots::blank`), and when it is complete the next unlocked shape gets it, chosen then
  (`finishRecording`): the shape keeps its sound until that moment, the old one fades out under the new, which starts on the beat. The
  replaced buffer is the blank of a later recording. Stop drops a recording that is not complete. Changing a slot's length or the BPM affects the **next** recording of that slot only; imported sounds
  keep their own length (fixes §6.1, §6.4, §6.5). Input source, and **Gain** (per source) as the guide's SAMPLING
  card (Input 1, Input 2, Input 1+2 stereo, WireSampler output, Input + WireSampler output).
- **Players**: each buffer loops over its **Region** (start / end as fractions of the buffer, so a re-recording
  keeps it: fixes §6.7) at `rate = 2^(semitones / 12) × fileRate / outputRate`, forward, reversed or there and back (mirror), cubic
  Hermite interpolation (as Lauki), and faster than recorded a windowed sinc without aliasing (`CleanReader.h`), rate and gain smoothed (no zipper noise). A pass lasts exactly the region
  divided by the rate: the next one starts at the exact point and the one that ends fades out under it in 5 ms, over the sound
  after its end, or over its own last period, again and again, where there is none (`LoopEnds.h`). A tone is fitted to the loop, up to 1.5 % faster
  or slower, so that its end meets its beginning in step (`LoopEnds::stretch`; Smooth loops in SETTINGS, parameter `smoothLoops`, on at first).
- **Copies** (owner, 2026-12-31; before there were three effect modes): a shape has 0 to 4 **points** and each is a copy of the loop
  (`ShellEngine::renderCopies`), at its own volume (`pointVolume`, 0 = no such point; `copyLevel`: it fades in over the first 6 % of the way from the starting point). Without points the sound is exactly dry. A point
  keeps its number and colour when others go. Where it is: across how late it is, 0 to 1 of a pass of
  the loop (`copyShift`; on the quarters of its beats where it is put, `snapAcross`; what moves or is turned goes on them in the engine), up / down its pitch, an octave each way in semitones or on the notes of the Scale grid (`copyInterval`). The **rotation** turns the points round
  the middle of the edit square (`ShellEngine::turnPoint`), and they are heard as where they get to; the starting point stays. They go on a circle (owner); one that would leave the area, from near a corner, stays at its
  edge (`keepInside`) and comes back when turned on. `Shape::quad` and the recorded movements are the places before the rotation (`Model::quadOf`); `Model::pointsOf`, the ones seen and heard. A copy is a play head that begins when the loop goes by its point, once in each pass
  (`ShellEngine::placeCopies`, `startCopy`), and goes on by itself to the end of the sound (`followCopy`): its pitch follows the point, and where the point is taken meanwhile counts from the next time. The whole is divided by the root of 1 + Σ gain². Read by
  `dsp/CopyReader.h`, a shorter sinc than `CleanReader.h`'s: eight shapes with four copies each take some 14 % of a core at 0 st, and 50 % all at +36 st with every copy an octave over.
  The points' window (`QuadEditor::Ruler`) measures beats: as many whole ones as the sound needs at its own pitch (`Model::soundBeats`: the region; `windowBeats`: what is measured), so that the sound takes its part of them from
  the left, and grey after it. In Beat and Bar it is the repetition (`ShellEngine::cycleBeats`, at the sound's own pitch), points can be in its silence, and where the sound ends is as it is heard at that height; with Mirror, the
  sound once: the loop goes by each point twice (`ShellEngine::twice`), and as it comes back the voice begins at the end, backwards. Bars over 16 beats, parts of a beat under one. A red line says where the loop is (`Status::passPos`); only its two strips are painted. In a session, `pointsAcross: "sound"`; without it
  the points are from before, 0 to 2 beats, and `Model::renewPoints` puts them where they sound the same, once the sounds are there.
- **The fill**: `ShellEngine::fillSound (L, S, alpha)` gives a tone (HSL lightness: dark = low-pass, light = high-pass, mid grey / none = neutral) and a soft tanh drive (saturation; at
  four times the sample rate, `Oversampler.h`), both scaled by the fill's alpha. The **hue** is a resonance after the drive (`ShellEngine::fillPeak`, `peakHz`): 180 Hz at red to 4500 Hz at violet, logarithmic, and back down through the
  magentas; the band comes forward and the rest goes back, by saturation × alpha. It also spreads the copies (`ShellEngine::stereoFor (hue, S, alpha)`, -1..1): red = all in the middle, cyan
  = points 1 and 3 to one side, 2 and 4 to the other; saturation × alpha scales it, grey or no fill = 0.
- **Master**: Σ of the eight buffers × 0.5 → master Vol (dB, −60…+6, as the other apps, glides only while it
  moves) → nothing under 20 Hz (`Params::lowCut`, always on in the app) → **limiter** (`ixi/source/Limiter.h`, ceiling 0 dBFS, parameter `limiter`, on at first) → stereo out; L/R peak meters; **Rec WAV** (guide: 24-bit stereo, try-lock on the audio thread, frames
  counted, an empty recording leaves no file). A mono output bus gets the downmix on channel 0 (metered as heard;
  the sampler keeps WireSampler's stereo output); the other channels of the buffer are cleared. Host bypass = silence
  (`processBlockBypassed`).
- **The limiter's 3 ms** (`ShellEngine::latency`, told to the host; the same with it off): the meters, Rec WAV and what
  SAMPLING takes from the output come after it. The input and the beats wait as long before the sampler (`lateL`, `lateR`,
  `lateEdge`), so a slot holds the same as without it, from its beat on; a buffer that starts then starts `startAhead` in.
- **Another sample rate** (the sound card is changed): Rec WAV and the slot being recorded end, with a red toast.
- **Not a number**: values from outside are checked at the start of `process`; a voice that gives one starts again.

## 4. Model (`Model`, message thread)

- Shapes: position, points, mute, reverse, mirror, lock, region, movement path and vertex paths; selection (click, Shift +
  click, box selection, Ctrl/Cmd + A — it sets, not toggles: fixes §6.15), group drag clamped to the field (fixes
  §6.14), arrows (Shift × 5) clamped too.
- Sequence: 8 slots (1–12 beats, on / off), BPM, sync.
- **What the SHAPE card acts on** (guide §3, owner 2026-12-24): the selected shapes, or all eight when none is
  selected (`Model::cardTargets`). Badge `SHAPE 3 GREEN` / `3 SHAPES` / `ALL SHAPES` (solid amber, white text,
  `Badge::Tone::all`, when none or all eight are selected; the card stays white). Volume of several is relative
  (the slider shows the loudest; the others keep their dB differences, remembered while nothing else moves them;
  double-click: all to the default). Mute / Protect are lit only when all are on; a click sets them all. Forward / Reverse / Mirror is one button (Mixed: they differ).
  The square, its values, the region and the buffer line need one shape:
  disabled (faded) with none selected; with several they show one of them (`shown` is kept in the selection).
  Import with none selected (or a file dropped off the shapes) goes into all eight.
- Several selected shapes edit together (owner, 2026-12-21, as in Lauki): when the right-clicked shape is selected, every change in the card and in the shape menu goes to every selected shape —
  toggles (mute, reverse, lock) take that shape's new value, reset / random / snap / stop act on each, a drag in
  the points' window moves the same point (or all of them), or pulls out a new one, by the same amount in each (as a group drag on the field;
  Ctrl + drag records each one's vertex path), the region is the same fraction of each buffer, the field's
  double-click resets each. Copy sound to and the vertex numbers stay per shape.
- Import a file into the selected shapes' buffers (guide: several selected all take it); copy a shape's sound
  (buffer, region, reverse) to others (context menu, right-button drag; `Model::copySound` / `soundTargets`);
  clear all buffers.
- SAMPLING (Lauki's `SampleRecorder` adapted: no file per recording, no one-minute limit), sessions
  (`SessionStore` template), toasts.

## 5. UI

- **Top bar** (template): WireSampler + version + ixi logo link; **Play / Stop** (Space): starts / stops the loops and
  the clock (stopping also stops sampling); master box (badge "REC 3/8" while sampling, L/R meters, Vol); Rec WAV;
  Help; Panel and Full Screen (icons without text, 32 px). In narrow windows the buttons stay and the
  numbers go: peaks, value of Vol, tempo badge.
- **Full screen** (guide §3, V / F11 / Full Screen): only the field; the standalone's window goes kiosk
  (`Desktop::setKioskModeComponent`), a plugin's field fills the plugin's window. "Exit Full Screen" at the top
  right while the pointer is within 60 px of the top and nothing is dragged. Esc leaves (after cancelling a
  drag or closing Help) without stopping anything. Not saved.
- **Only what changes is drawn** (owner, 2026-12-31: all the CPU of their laptop with every shape still): with everything still, the lines under the shapes and the metronome's dot
  (`FieldComponent::nextFrame`, `movingParts`); of what moves, its shape. The whole field only on a change, a drag or a ring. Each shape is drawn clipped to its own rectangle: a clip of several
  is slow in JUCE's software renderer. A test compares frames: nothing may differ outside the parts.
- **Frame rate**: the field and the square are drawn at 60 Hz while a shape or vertex moves or is dragged, 15 Hz otherwise
  (the guide says 15 Hz for animation: DECISIONS, 2026-12-26).
- **Field**: background colour, guides (G: the pitch grid, vertical lines), the 8 shapes; hover tooltip
  (shape n, pitch in st, volume in dB, buffer length, fill, rotation, the effect's eight values).
- **Side panel cards**:
  1. **SHAPE** — the selected shape (the original's edit area): eight coloured buttons to pick a shape (the
     original's dock, for shapes that move; they show the fill); a small **Fill** swatch and **Random Colour** under the sliders
     (it opens a ColourSelector with alpha and a No fill button in a CallOutBox; right-click = no fill;
     both edit the shapes the card acts on); what each point is, in mono (`1 +7 st 1/2 beat`); **Edit Paths**
     with **Clear movement** on their right (the shapes' and vertices' paths; disabled when nothing moves); in parts, POINT VOICES (with Chance, Rotation, Reset and Random) and MOVEMENT (with Speed) after the shape's own (DECISIONS, 2027-01-01);
     Mute / Forward, Reverse or Mirror / Free, Beat or Bar / Protect (`lock` in the code) / Reset / Random; Volume, **Detune**, **Chance**, **Rotation** and **Speed** sliders (double-click: default / off / 0 / ×1); the
     guide's **Region (Start / End)** of its buffer; the buffer's length and name, and under it
     `Import sound…` | `Clear sound` (ConfirmButton: asks only when it would clear all eight).
  2. **SAMPLING** — the guide's card adapted: source, Gain, mini meter, badge READY / NEXT BEAT / ● REC slot n,
     `● Sample (R)` / `■ Stop (R)`; `Clear all buffers` (ConfirmButton) | `Hide Sequence (S)` on one row.
  3. **SCENES** — eight numbers (empty, full, the one chosen), `Load` | `Save` (ConfirmButton: asks only over a full one), **Time** (0 to 5 min, exponential). Folds; open at first.
  4. **SESSIONS** — the Session rows (the guide's `SessionRow`); the four presets (`presets/`, guide §5) in the
     menu from the start: shapes without `buffer`, so they keep the user's sounds and background image. Folds (guide §3): closed at first, its
     badge then names the session ("None selected", "No sessions").
  5. **SETTINGS** — Pitch Range + Grid; Background | Hide Guides (G); **Image** (`Load Image` / its name | `×`), and
     with an image **Amount** (35 %) and **Fit** (Stretch | Crop); Pitch on / off, Sync to host
     on / off, Smooth loops on / off, Limiter on / off (amber badge: the most it took off in the last second); `reset to default` as the last row. Folds: **closed at first in WireSampler** (the guide opens it: here the
     panel would not fit at 1280 × 960 with the image rows); closed, a badge with the grid or scale.
  **Background image** (guide §3): drawn once into the field's cached guides layer (colour, image × Amount, guides;
  key: size, colour, image id, Amount, Fit), under the shapes, also in full screen; `G` hides the guides, not the
  image. A PNG / JPG dropped on the window (also over a shape) is the background; the pictures inside a dropped folder
  are ignored. Sessions and the plugin state **link** it: `settings.image = { path, name, amount, fit }`, found like a
  sound (`SessionStore::resolveFile`). Not found: the plain colour, a red toast with its name, and the link stays. An
  older session with a copy inside (`data`, no `path`) still opens and keeps it. Read off the message thread
  (`Model::readImage`, `BackImage::load / unpack`). The ink of guides and texts goes light or dark by the colour and the
  image together (`Model::isFieldDark`). `reset to default` and `new session` remove it.
  The cards move by a small bar at their top (guide's row 40, `ixi/ui/CardStack.h`; `cardOrder`, only when it is not the app's); a double-click on it folds the card.
  A click on the title line folds a card (an 8 px triangle before the title); the state is plugin state
  (`shapeOpen`, `sessionsOpen`, `settingsOpen`), not session data. `reset to default` puts order and folds back. SAMPLING never folds (guide: allowed for WireSampler, owner's OK).
  The SHAPE card shows the colours of one to three selected shapes before its title (14 × 14, or 9 wide each).
  The whole panel fits at the default 1280 × 960 without a scroll bar with SETTINGS closed (a plugin test checks
  it; 911 of 916 px with SETTINGS open and no image, a scroll bar with the image rows).
  A click on an empty part of the panel (or on a label or a button) leaves the keyboard where it was
  (`setMouseClickGrabsKeyboardFocus (false)` on the panel, its viewport and its content, guide §10): the arrows go on
  moving the shapes, and a menu in use keeps them.
- **Mouse** (decisions 11–13): click a shape = select and show it in SHAPE (Shift adds); drag = move (the
  group), and what was moving stops (a press of under 0.25 s on one that moves is always a click: `ClickOrDrag.h`); **Shift + drag** = keep to the main direction (horizontal or vertical); **Ctrl / Cmd + drag** (held; not a letter: Linux stops a trackpad while one is) = record the
  movement (also on a vertex in the quad editor; not Alt, which Linux window managers take); double-click = reset its quad; mouse wheel = volume, Ctrl / Cmd
  + wheel = rotation; right-click = shape menu at mouse up (guide §3: header "Shape n (colour)" or "N shapes";
  mute / unmute, loop → forward, reverse, mirror, import sound…, copy sound to → shape n, copy all to → shape n, clear sound, protect sound, effect → mode — snap to pitch
  0, stop movement, stop vertex paths, reset shape, random shape — stop / play (the top bar's button), stop all movements, random places; on a shape
  outside the selection it selects that shape first); **right-drag** (Ctrl + drag on a Mac) from a shape onto
  another = copy its sound (buffer, region, reverse) there, onto a selected shape the whole selection but the
  source (with Shift, copy all: `Model::copyAll`; a label next to the pointer says "copy sound" or "copy all"; copy cursor, dotted blue line, targets ringed; < 4 px = the menu; Esc / empty space / the source =
  nothing); audio files dropped on a shape go into it (a selected one: the selection), ringed with a "Drop here"
  label while dragged, elsewhere into the selected shapes; drag on empty space = box selection.
- **Keys**: Space play / stop · R sampling · arrows move the selection (Shift × 5) · Ctrl/Cmd + A select all ·
  Ctrl / Cmd (held) + drag record · G guides · S sequence bar · Q square · E edit paths · H / ? help · V / F11 full screen · Esc: one thing per press, the first that applies (guide §3): cancels a drag (everything back as it was, a movement being recorded is dropped), closes the help, leaves a text box, leaves full screen, clears the selection; it never stops the sound, the sampling or a movement, and held it does not go on to the next step · 1–8 select shape n.
  (Changes from the original: Space was sampling; R + drag, H / V + drag and C + click are replaced by Ctrl + drag,
  Shift + drag and the context menu.)

## 6. Host parameters (APVTS, automatable)

play, sampling, master Vol, BPM, sync to host, pitch min, pitch max, grid, scale, pitch on / off, limiter, overdub, smooth loops.
Shape positions, quads, paths, regions and slots are **state, not parameters** (guide §6: they move by themselves).

## 7. Sessions and state

- Guide §5: JSON with `"app": "WireSampler"`, schema version, settings (also `sequenceVisible`), the 8 shapes (position,
  `points` (four entries, `{ x, y, volume }` or null; the older `quad`, a square with its vertices pulled in, is read as points), volume, `fill` (`#aarrggbb`), `rotation`, `detune`, `moveSpeed`, mute,
  reverse, lock, region, paths), the sequence, and the 8 buffers by file path. Name `wiresampler-<date>.json`.
- **The sounds inside** (guide §4): a buffer whose content is one of the app's is written as `{ path: "builtin:<name>", name }`
  (`Model::bufferIsBuiltIn`, `readBuiltIn`); an unknown name is told as missing. `Model::loadBuiltInSounds` in the constructor.
- **Buffers on disk** (decision 5): on Save, every buffer that only exists in memory (recorded, or copied) is written
  next to the session as `<session>-buffer<n>-<date>-<time>.wav` (32-bit float stereo); imported files are referenced by their
  path. Loading reads them back; the missing ones are told in a toast, and their links stay in what is saved (`Model::lost`).
- **Tidying** (DECISIONS, 2027-01-01): the app on its own writes in `state/standalone/<instance id>/`, and sends to the trash what it no longer uses (`Model::setStandalone`); a plugin never does.
- **Files** (DECISIONS, 2027-01-01): the file of a recording is never written over, so that one that is there has the sound that its name says. `WholeFiles.h` writes it as `.part`, looks at it and
  only then gives it its name; also the session. `BufferInfo` tells by `BufferData::id` + `version` whether a file is still that of the buffer.
- **Plugin state** (DAW project, standalone reopen): same JSON; buffers that only exist in memory are written in the
  background to `~/Music/WireSampler/state/<instance id>/buffer<n>-<date>-<time>.wav` and referenced
  from the state, so a DAW project or the standalone reopens with its loops. The state is made every second, for the hosts that ask from another thread: the recordings that only those
  states have named are deleted when they are replaced (`Model::written`, `keepFiles`, `dropFiles`). `StateText.h` keeps the text of the movements and of the sessions in the list from one to the next.
- `new session` empties the buffers and puts the shapes at random places without points (as the original's
  start); `reset to default` resets the settings and keeps buffers and shapes.

## 8. Guide checklist (§12)

| Item | In WireSampler |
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
| SESSIONS, SETTINGS (fold) | yes |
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
4. Sequence bar, SAMPLING, SESSIONS, SETTINGS, help.
5. Screenshot, README, STATUS; the owner tries the Linux build ("sube").
