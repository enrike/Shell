# Shell (2003, Macromedia Director + Pure Data) — analysis of the original

Source: `shell_win.zip`, "Shell. version alpha 0.1 -- 23-9-03 -- www.ixi-software.net" (Windows). Two programs
that talk over a socket:

- **Interface**: a Director 8.5 projector (`shell.exe`) that opens the movie `app` (stage **800 × 600 px**, movie
  tempo **30 fps**) and two palette windows (MIAWs): `ge_m` ("GENERAL") and `pr_m` ("SETTINGS", the presets). The
  movies are saved **without the Lingo source text**, so their bytecode was decompiled with ProjectorRays
  (`projectorrays decompile`, version from GitHub, Dec 2026). The decompiled code reads well (names of handlers,
  properties and globals are kept; comments are lost).
- **Sound engine**: a Pure Data patch (`shell/shell_main.pd` and its abstractions), started by the interface with
  `pd.exe [-nogui] -audiobuf <ms> shell/shell_main.pd`. The interface sends it text messages through the
  `flashserver` external (XML socket, port 31337); Pd answers once per recording (`[#recOn: n]`).

Also in the package: `readme!!.htm` (same text as the in-app help), four screenshots in `docs/`, a Pd 0.36/0.37
build with sources, the externals `arraycopy`, `arraysize`, `flashserver`, `zexy` (DLLs), and the eight sounds of
the movie's only preset (`files/app/sounds/newset0_0..7.wav`, 44.1 kHz 16-bit mono, 2.5–5 s).
**None of the original files are in this repository.**

References such as **`buffer.mouseDown`** mean *Director script `buffer`, handler `mouseDown`*. `MOVIE` is the movie
script of `app` (cast member 1). `ge_m:` / `pr_m:` prefix scripts of the palettes. Pd references name the patch file
and the object (`qsample.pd [pd filterv]`). Sprite numbers (channels of the score) are given where the code uses them.

---

## 1. The idea

Shell is a **live looping sampler for performance**, "originally created to be used with an acoustic instrument
(like drums)". The sound input fills **eight buffers in turn**, each one a loop whose length is a number of beats
at a global BPM; each buffer plays its loop all the time, and when the eighth has been filled the first one is
recorded again, and so on until sampling is stopped. Sounds can also be imported from disk into the buffers.

Every buffer is drawn on the field as a small **shape** (a four-vertex polygon in its own colour). Its **place on
the field** plays its loop: **left–right = pitch/speed, bottom–top = volume**. Its **form** — how far each of the
four vertices has been pulled in from its corner of a square, edited in a 200 × 200 px **shape edit area** — sets
the **effects** applied to that buffer (a flanger and a tremolo). Shapes can be dragged, constrained, and their
movement (or the movement of their vertices) can be **recorded and replayed in a loop**, so the field keeps
changing the sound by itself.

Readme, verbatim (the same text is the in-app help, field `shorcutRef`):

> The interface is connected to the sound engine allowing to control transformations applied to different samples
> by manipulating the shape and location of different polygons in the interface. Shell was originally created to
> be used as a performance tool possibly with an acoustic instrument (like drums). The sound from the instrument or
> sound source fills the buffers creating up to 8 simultaneous loops. Each buffer playes authomaticly after it has
> been filled. When all the buffers are full it starts again filling them from the first one. This keeps over and
> over again unless you stop the sampling function. The length of this buffers can be set (in compasses) from the
> control bar at the top (sequence bar). The BPM can be set at the top right corner. Shell can be also used as a
> sample player and sounds can imported directly from the hard drive into he buffers.

Screen (from `docs/shell_1.gif`): the field (white stage) with the eight shapes; top left the **shape edit area**
(200 × 200) with the **sample length bar** under it; at the top the **sequence bar** (eight small squares at
different heights, the number of beats above each), the `sample →` switch and `120 bpm`; top right `sound ON`
(connection to Pd); at the bottom the **menu bar** (a dock with the eight shape icons); two floating palettes:
GENERAL (pitch range, volume, mute, effects, pitch, flush snd, rec2disk, help) and SETTINGS (presets).

---

## 2. Objects in the 2D space

Three kinds of object live on the field: the **8 shapes** (sprites 11–18), the **8 sequence slots** (sprites
31–38, in the sequence bar at the top of the stage) and, as a separate view of one shape, the **shape edit area**
(sprite 951). There are no collisions. Relations: shape *n* ↔ buffer *n* ↔ sequence slot *n* (§3.3), and, while
sampling, a green line from the slot that is recording to the shape of the buffer being filled.

### 2.1 Shape (buffer) — properties (`buffer`, sprites 11–18)

| Property | Meaning | Values | Source |
|---|---|---|---|
| `loc` | centre on the stage | px; **x → pitch**, **y → volume** (§3.4, §3.5) | `buffer.sendSpLoc` |
| quad (in the edit area) | four vertices + a fixed "tail" point | px in a 200 × 200 square (§2.4) | `shapesDrawing.myPointList` |
| `myoriginalcolor` | fixed colour of shape *n* | black, red `#ff0000`, green `#00ff00`, blue `#0000ff`, grey `#505050`, orange `#dc8c50`, sea green `#50dc8c`, violet `#8c50dc` | `shapesDrawing.beginSprite` (`mycolorlist`) |
| `mymuteFlag` | muted (sends volume 0) | 0/1; drawn at 25 % opacity | `buffer.mute` |
| `myreverse` | play direction (1 = **forward**, 0 = reverse; the name is inverted) | 0/1 | `buffer.reversesound` |
| lock (`gActiveBufferFlaglist[n]`) | excluded from sampling (keeps its sound) | 0/1; a 4 × 4 lock icon on the shape | `buffer.tooglelock` |
| `mypath`, `mycounter` | recorded movement of the shape and its play position | list of stage points, one per frame | `buffer.exitFrame` |
| region | start and length of the part of the buffer that loops | px of a 200 px bar (§2.5) | `app:sample_lenghtSc` |

**Always 8 shapes**: no create or delete. At start-up they are put at **random places** (`MOVIE.randomLocs`, called
once from `reconnect.exitFrame`): x in 10…790, y in 10…570.

### 2.2 Shape — look (reference only)

- A **24 × 24 px** sprite whose bitmap is the quad of the edit area scaled down (factor 200/24), drawn with 1 px
  lines in the shape's colour: the four sides plus a line from the middle of the left edge — the fixed fifth point
  `(0, 100)` — to vertex 1 (`MOVIE.drawshape`, `buffer.redrawImg`). So an untouched shape is a square with a short
  "tail"; shapes look like the polygons of the edit area (the "shell" of the name).
- Muted: 25 % opacity (`buffer.mute`).
- Selected: a separate 28 × 28 frame (`selectionMarquee`, sprites 21–28) around it (`buffer.doselection`).
- Locked: a small lock icon on it (sprites 41–48).
- Being recorded: a **green 28 × 28 frame** (`recMarquee`, sprite 8, `rgb(6,255,6)`) and, for 200 ms, a green line
  drawn on the background from the sequence slot to the shape (`sequ.drawRecline`, `buffer.highliteRec`). The line
  is erased after 200 ms; `Q` clears the background image (`MOVIE.cleanstage`).
- Hover a shape: nothing. Hover the edit area: an info field with the eight vertex values of the shown shape
  (`MOVIE.doInfoField`, e.g. `1H: 0.0 / 1V: 0.0 / … / 3H: 24.0 / 3V: 33.0`).

### 2.3 Movement and automatic behaviour

- **Shapes do not move by themselves**, except when they **replay a recorded path** (`buffer.exitFrame`): holding
  **R** while dragging a shape records its position **every frame**; on release the shape replays the list, one point
  per frame, in a loop, forever ("R and drag - Record shape path or movement of shape"). Each replayed point is sent
  to Pd, so pitch and volume follow. "stop movement" (context menu) clears the path; "stop all shapes" clears every
  path. Speed = the frame rate of recording = the frame rate of replay (30 fps in the movie).
- **Vertices** can be recorded the same way in the edit area (`shapesDrawing.mouseDown` / `exitFrame` /
  `runAllShapes`): holding **R** while dragging a vertex records that vertex; holding R while dragging the whole
  quad records all four. Replay is one point per frame, in a loop, for every shape (also the ones not shown), and
  sends the new values to Pd every frame. "stop vertex" (shape menu) / "Stop" (vertex menu) clear them;
  "restart shape" clears them and resets the quad.
- Nothing else is automatic on the field. The sampler (§3.3) runs on its own in Pd once switched on.

### 2.4 The shape edit area (`shapesDrawing`, sprite 951)

A 200 × 200 px white square at the top left of the stage showing the quad of the **shape last clicked**
(`gDisplayedSp`) in large, with the vertex numbers 1–4 next to the corners (`drawRefPoints`). Nothing is shown
until a shape has been clicked.

- **Quad**: vertices 1–4 start at the corners — 1 top left `(0,0)`, 2 top right `(199,0)`, 3 bottom right
  `(199,199)`, 4 bottom left `(0,199)` — plus the fixed tail point `(0,100)` (`initshapes`).
- **Values sent to Pd** (`calcVertexValues`): for each vertex, its **horizontal and vertical distance inward from
  its own corner**, in px (absolute values, `parsePointListForPD`): `1H = x1`, `1V = y1`, `2H = 199 − x2`,
  `2V = y2`, `3H = 199 − x3`, `3V = 199 − y3`, `4H = x4`, `4V = 199 − y4` (±1 px). So the untouched square gives
  all zeros, and **the further a vertex is pulled in from its corner, the stronger its effect** (§3.6). Range
  0…~200 each; a vertex dragged outside the square gives its absolute distance. With **Effects off** all eight
  values are sent as 0.
- Mouse:

| Action | Result | Source |
|---|---|---|
| Drag near a vertex (< 20 px) | move that vertex (no limit) | `getClosestVertex`, `exitFrame` |
| Drag elsewhere | move the whole quad; it stops as soon as a vertex would leave the square | `dragShape` |
| R + drag | record the vertex (or the four vertices) as above | `mouseDown`, `exitFrame` |
| Double-click | reset the quad to the square, stop its vertex paths | `resetShape` |
| Right-click near a vertex | vertex menu: `-- Vertex n --` / **Reset** (vertex back to its corner) / **Stop** (stop its path) / **Start** (does nothing) | `MOVIE.showVertexMenu`, `vertexmenu`, `MOVIE.executeVertexMenu`, `resetvertex`, `stopVertex` |
| Hover | info field with the eight values | `mouseEnter` |

### 2.5 The sample length bar (`app:sample_lenghtSc`, sprite 952)

A **200 × 9 px** bar under the edit area: the **region** of the shown shape's buffer, drawn as a band in the
shape's colour. Drag near an edge (< 15 px) to move that edge (at least 2 px apart), drag inside to move the band,
double-click = whole buffer. Every movement sends `sample <n> points <start> <length>` (px of the bar); the reset
sends `sample <n> reset`. In Pd the region is `start/200` and `length/200` of the buffer (`qsample.pd [pd conv]`).
This is the guide's **Region (Start / End)**, one per shape.

### 2.6 Sequence slots (`sequ`, sprites 31–38) and BPM (`bpmScript`)

- Eight 13 × 13 squares in a row at the top of the stage. Each can be dragged **vertically between y = 35 and
  y = 140**: the lower it is, the longer the slot. Value = `integer((y − 35) × 0.1 + 1)` = **1…12 beats** (Lingo
  rounds), shown above the square (fields 51–58). Default 2. On release: `seq v1 … v8` to Pd.
- **Right-click** a slot switches it off (30 % opacity, value 0 → skipped by the sampler) or on again.
- While sampling, the slot that has just finished turns green (`sequ.drawRecline`).
- **BPM**: the text `120 bpm` top left of the bar; drag vertically on it (up = faster): `bpm = 120 − Δy`, 1…700. On
  release: `bpm <n>` to Pd.
- `sample →` (`recLed`, sprite 7): click (or **Space**) = sampling on/off; red while on.

### 2.7 What the user does with the shapes (mouse)

| Action | Result | Source |
|---|---|---|
| Click a shape | select it (others deselected unless it was already selected; Shift adds); show it in the edit area and the sample length bar | `buffer.mouseDown`, `displayMeOnEditWindow` |
| Drag a shape | move it (selected shapes move with it, offsets kept); pitch and volume follow every frame | `buffer.exitFrame`, `prepareDrag` |
| **H** + drag / **V** + drag | keep the vertical / horizontal position (move only horizontally / vertically) | `buffer.exitFrame` |
| **R** + drag | record the movement (§2.3) | `buffer.mouseDown`, `exitFrame` |
| **C** + click a shape, then move onto another | **copy the sound** of the first buffer into the second (`copysound a b`); a small wave icon follows the mouse meanwhile | `buffer.mouseDown`, `buffer.mouseEnter`, `waveShapeGraph` |
| Double-click a shape | reset its quad (as in the edit area) | `buffer.mouseDown` → `shapesDrawing.resetShape` |
| Right-click a shape | shape menu (below); also shows it in the edit area | `buffer.rightMouseDown`, `MOVIE.showContextMenu` |
| Drag on empty field | rubber-band selection; Shift adds | `gotheframe`, `selectionScrpt` |
| Click / right-click an icon in the dock (bottom) | same as on the shape (to catch moving shapes) | `thumbnail` (sprites 961–968) |

Shape menu (`contextMenu` text, `MOVIE.executeContextMenu`): **mute/unmute** · **reverse sound** · **import sound**
(file dialog, WAV/AIFF, into this buffer) · **lock sound** (exclude from sampling) · — · **snap to pitch 1** (x to
the middle of the stage) · **stop movement** · **stop vertex** · **restart shape** · **random shape** (four random
vertices, 1…200 each) · — · **stop all shapes** · **random locs** (every shape to a random place).

### 2.8 Keyboard

`MOVIE.keyDown`, the menu (`fileMenu`, Ctrl shortcuts) and keys held during a click:

| Key | Action |
|---|---|
| Space | sampling on / off |
| ← → ↑ ↓ (with a selection) | move the selected shapes 1 px (Shift: 5 px) |
| Ctrl + A | select all shapes |
| Q | clear the background drawing (green record lines) |
| R / H / V / C held while clicking | record path / horizontal only / vertical only / copy sound (§2.7) |
| Ctrl + N / O / S / D / Q | new / open / save / save as session, quit |
| Ctrl + E / M / C | show/hide edit area / dock / sequence bar (hiding the sequence bar stops sampling) |
| Ctrl + P / G | show/hide the Presets / General palette |
| Ctrl + 0…9 | master volume 0, 20, 30 … 100 (Pd dB, §3.7) |
| Ctrl + R | reconnect to Pd |
| Ctrl + F | flush (silence) all buffers |
| Ctrl + T | start / stop recording to disk |
| Ctrl + H | help |

### 2.9 Palette controls (behaviour only; the GUI is not ported)

- **GENERAL** (`ge_m`): **Pitch** range — two-handle bar 100 px wide (`ge_m:sample_lenghtSc`), shown ×5 as
  `15 to 485` (default, `setlimits 3, 97`), double-click = `0 to 500`; sends `pitch <range> <lower>` (px) and
  re-sends every shape's place; disabled while Pitch is off. **Volume** slider 0–100 (`volSlider`, on release
  `vol <n>`). Check boxes **MUTE** (master mute toggle), **EFFECTS** (on: vertex values are sent; off: zeros),
  **PITCH** (off: every shape plays at the middle of the pitch range). Buttons **FLUSH SND** (silence all buffers),
  **REC2DISK** (blinks while recording), **?** (help).
- **SETTINGS** (`pr_m`): the presets (§3.9): a name menu (editable name, ≤ 10 characters), **LOAD**, **DELETE**,
  **SAVE**, **OVERWRITE**.
- Start-up screen (`load_mode_PD`, `PDopenMode`): show or hide the Pd window, audio buffer in ms (default 68).

---

## 3. Sound process

### 3.1 Overview

```
adc~ L + R ──► tabwrite~ (the buffer chosen by the sampler, §3.3)
                                                                            per shape n (qsample.pd), 8 times
buffer n ──► tabread4~ (loop over its region, speed from x, §3.4) ──► flanger + tremolo (quad, §3.6) ──► × volume(y) (§3.5)
                                                                                                          │
Σ 8 shapes × 0.5 ──► × master (Pd dB, 50 ms ramp, mute) ──► dac~ (the same mono signal on both channels) ──► rec2disk (writesf~ 2)
```

The interface only sends messages; all sound is computed in Pd (sample rate assumed **44.1 kHz** everywhere).
**The output is mono** (no pan anywhere).

### 3.2 Messages interface → Pd

`shell_main.pd [route seq bpm sample togglerec vol toogleplay flushsnd quit mute bufferlist copysound pitch rectodisk savesounds load]`:

| Message | From | Effect in Pd |
|---|---|---|
| `seq v1…v8` | `sequ.mouseUp`, `MOVIE.updateAllInfoToPD` | table `seq`; then **every buffer n is resized to v_n beats** (`qsample.pd [pd resetmyarray]`) |
| `bpm n` | `bpmScript.mouseUp` | metronome period and "msecpercompass" = 60000 / bpm |
| `sample n loc H V` | `buffer.sendSpLoc` | pitch from H, volume from V (§3.4, §3.5) |
| `sample n shape h1 v1 h2 v2 h3 v3 h4 v4` | `shapesDrawing.sendShape` | effect parameters (§3.6) |
| `sample n points start len` / `sample n reset` | `app:sample_lenghtSc` | region (§2.5) |
| `sample n reverse 0/1` | `buffer.reversesound` | direction |
| `sample n path <file>` | `MOVIE.importSoundFile`, `MOVIE.loadPreset` | `soundfiler read -resize` into buffer n (first channel only) |
| `togglerec 0/1` | `MOVIE.tooglesampling` | sampler on / off (§3.3) |
| `bufferlist f1…f8` | `buffer.tooglelock` | table `activebuffers` (0 = locked) |
| `copysound a b` | `buffer.mouseEnter` | `arraycopy a-sample b-sample` |
| `pitch range lower` | `ge_m:sample_lenghtSc.sendLimitsToPD` | pitch range (§3.4) |
| `vol n` / `mute 1` | `volSlider`, `MOVIE.vol`, `MOVIE.toogleMute` | master level (Pd dB) / mute toggle |
| `flushsnd 1` | `MOVIE.flushsound` | every buffer filled with zeros (`[pd clearall]`) |
| `rectodisk 0/1` | `MOVIE.toogleRecording` | `rec.pd` toggles `writesf~ 2` (file `../Y_M_D_Hh_Mm_Ss`, WAV) |
| `savesounds <folder> <preset>` | `MOVIE.saveNewPreset`, `saveFileAs` | each buffer written to `../files/<folder>/sounds/<preset>_<n>.wav` |
| `quit 1` | `MOVIE.stopMovie` | Pd quits |

Pd → interface: `[#recOn: n]` (`client 1 …`) each time a recording starts; the interface ignores the number and
advances its own counter (`MOVIE.dealWithData` → `sequ.drawRecline`).

### 3.3 The sampler (`shell_main.pd`)

- **Buffers**: arrays `0-sample` … `7-sample` (one per shape). At load every one is set to 2 beats.
- **Beat**: `metro` with period **60000 / bpm ms** (`[pd bpmtomillisecs]`; its comment asks "120 bpm = 500 millisecs
  per compass ?": the code calls a beat a "compass", but it is one beat). Default 120 bpm.
- **Buffer length** = `seq[n]` × 60000 / bpm ms (`[pd resetmyarray]`, `* 44.1` samples). Every `seq` message
  resizes **all** eight buffers (Pd keeps the content that fits, zeros after it). The demo sounds are 2.5 / 3.5 /
  5 s = 5 / 7 / 10 beats at 120 bpm.
- **Sampling on** (`togglerec 1`, Space): the slot counter (`mycounter 8`) moves to the next slot whose value is not
  0 (`select 0 → try next`), the beat counter (`mycounter 3`, limit set to `seq[slot]`) starts, the buffer counter
  (`mycounter 8`) moves to the next **unlocked** buffer (`tabread activebuffers → select 0 → try next`), and
  `tabwrite~ <n>-sample` starts writing **L + R of the input** into it from the start. After `seq[slot]` beats the
  next slot and the next unlocked buffer start, and so on round the eight, **forever, overwriting the oldest
  buffer**, until `togglerec 0`, which stops the metronome (the buffer being written finishes filling).
- Normally slot n records into buffer n and both have the same length; locked buffers or slots that are off make
  the two counters drift apart (§6).
- **Playback never stops**: each buffer loops all the time (§3.4), also while it is being written, so a new
  recording is heard as the write head passes. (The readme's "plays automatically after it has been filled" is how
  it sounds, not a separate start.) A `toogleplay` message exists in Pd but the interface never sends it.

### 3.4 Pitch from x (`qsample.pd`: `[pd filterv]`, `trans 500`, `phasor~`)

Each buffer is read by `phasor~ f → × len → + offset → + 1 → tabread4~` (4-point interpolation), a loop over its
region (`offset`, `len` in samples) at speed `rate`:

```
f    = rate × 44100 / len × dir        (dir = +1, or −1 when reversed)
H    = x of the shape, 0…800 px        (H = 400, the middle, when Pitch is off)
v    = 5 × lower + 5 × range × H / 800  (lower, range: the General pitch bar, px 0…100; default 3, 94)
rate = v / max(1, 500 − v)              ("trans 500")
```

With `u = v / 500` (0…1, the place inside the pitch range): **`rate = u / (1 − u)`** — a logistic curve: the middle
of the range plays at the original speed, it is symmetric in octaves (`u = 0.25 → ⅓`, `0.75 → 3`, i.e. ±19 st;
`0.9 → 9`, +38 st), it tends to **0 at the left** (stop) and grows without limit at the right (clamped at 500×). With
the default bar (3…97) a shape plays from about **−60 st to +60 st** across the stage; the full bar (0…100) goes from
silence (rate 0) to ×500. "snap to pitch 1" puts the shape in the middle of the stage (rate 1 only if the range is
centred). Pitch and speed change together (tape-style). Speed changes are immediate (no glide). Unit shown to the
user: the bar ×5, "15 to 485" (no musical unit).

### 3.5 Volume from y (`qsample.pd`: `* 0.0016 → * 10 → trans 10 → / 10 → *~`)

```
V    = 600 − y of the shape (0 at the bottom … 600 at the top; 0 when muted)
x    = 0.016 × V                         (0 … 9.6)
gain = x / max(1, 10 − x) / 10
```

i.e. with `t = V / 600`: `gain = 0.96 t / max(0.1, 1 − 0.96 t)`: **silent at the bottom**, ≈ −40 dB at 10 % of the
height, −30 dB at 25 %, −21 dB at half height, −4 dB at 90 %, −0.4 dB at the top. Applied as a float into `*~`:
it jumps at every message (up to 30 per second), no smoothing.

### 3.6 Effects from the quad (`qsample.pd` → `here_all_the_effects.pd` → `xxxflanger.pd`, `tremolo.pd`)

Per buffer: `y = 0.5 × tremolo(x + flanger(x))` (the flanger output is wet only; the dry signal is added before the
tremolo). Vertex values (§2.4, px 0…~200) are scaled in `qsample.pd` and the effect patches:

| Vertex value | Scaling | Parameter | Range (px 0…200) |
|---|---|---|---|
| **1H** | × 0.1 | **tremolo rate** (`osc~` Hz) | 0…20 Hz |
| **1V** | × 0.5, Pd dB → `dbtorms`, 100 ms ramp (`qgain`) | **tremolo depth** (gain of the modulated copy) | −100…0 dB (≈ 0 below 1V ≈ 120, 1 at 200) |
| **2H** | × 1.5 × 0.1, 100 ms ramp (`qslew`) | **flanger base delay** (`vd~`) | 0…30 ms |
| **2V** | × 0.5 × 0.01, clamped 0…1, 100 ms ramp | **flanger feedback** (`qvd` recirculation) | 0…100 % |
| **3H** | × 1.5 × 0.1 (`sig~`) | **flanger LFO depth** (`qring` amplitude) | 0…30 ms |
| **3V** | × 1.5 × 0.1 | **flanger LFO rate** (`qring` `osc~`) | 0…30 Hz |
| **4H** | × 0.5, Pd dB → `dbtorms`, 100 ms ramp | **flanger wet level** | −100…0 dB |
| **4V** | — | **not used** (the `unpack` outlet is not connected) | — |

```
flanger(x) = wet × vd~(delay line of x + feedback × flanger output, 2 s max)
             delay(t) = base + depth × cos(2π × lfoRate × t)   [ms]
tremolo(s) = 0.5 × (s + depth_t × s × cos(2π × rate_t × t))      (an amplitude modulation added to the signal)
```

Because both levels are in Pd dB (100 = unity), the flanger and the tremolo are inaudible until the vertex is
pulled in more than about half way (1V or 4H ≈ 120 px → −40 dB) and reach full level at the opposite side. The
untouched square (all zeros) and **Effects off** both give the dry signal: `y = 0.25 × x`.

`here_all_the_effects.pd` also has a delay (`qdelay`) whose output is **not connected** ("not used now"), and an
on/off toggle per effect whose only action is to zero the parameters once (the next shape message sets them again):
the effects cannot really be switched off in Pd.

### 3.7 Master, mute, recording to disk

- Sum of the eight buffers × 0.5 → **master level in Pd dB** (`[pd output]`: `dbtorms`, 50 ms ramp): 100 = unity, 75
  = −25 dB, 0 = silence. Pd starts at 100; the Director global `gVol` starts at 75 but is sent only when the slider
  is released. Ctrl + 0…9 send 0, 20, 30 … 100.
- **Mute** (General): toggles the master between 0 and the last level.
- **Rec2disk** (Ctrl + T): `writesf~ 2` of the master (both channels the same) to a WAV in the application folder
  named with the date and time.

### 3.8 Copy, flush, import, lock

- **Copy sound** (C + click A, enter B): `arraycopy` A → B (the whole buffer; how `arraycopy` treats a longer source
  was not checked — the DLL is not documented in the package).
- **Flush** (Ctrl + F, FLUSH SND): every buffer set to 0 (lengths kept).
- **Import sound** (shape menu): `soundfiler read -resize` → the buffer takes the file's length (first channel only,
  no sample-rate conversion) until the next `seq` message resizes it again (§6).
- **Lock sound**: the sampler skips that buffer.

### 3.9 Presets and sessions

- **Presets** (SETTINGS palette, `MOVIE.saveNewPreset`, `loadPreset`; list kept as text in field `displaysDataBase`
  of the movie). Each holds: name, BPM, pitch (on/off flag, bar limits), master volume, effects on/off, sequence
  (on/off flags and y of the eight slots), shapes (place, mute, direction, movement path and its position), quads
  (points, vertex paths and positions). **Not stored**: regions, locks, the selection. Saving also writes the
  eight buffers as `<preset>_<n>.wav`; loading re-reads them (§6.2). The movie ships with one preset, `newset0`
  (120 bpm, pitch 0…100, vol 75, slots 5 5 7 10 7 7 5 5 beats, shape 4 with a recorded path, shapes 5 and 6 with
  vertex 4 paths).
- **Sessions** (File menu): the whole movie saved as `<name>.shl` in `files/<name>/`, with the WAVs of every preset
  in `files/<name>/sounds/`. "New" reopens the original movie. The readme warns that the menus can halt the link
  to Pd during a performance.

---

## 4. Handler index

| Topic | Handlers / patches |
|---|---|
| Globals, start-up | `MOVIE.prepareMovie`, `load_mode_PD`, `PDopenMode`, `MOVIE.openPD`, `MOVIE.doMiaws`, `reconnect` (`randomLocs` at start), `flashserver` (3 s connection timeout) |
| Link to Pd | `MOVIE.sendmsg`, `MOVIE.GetUrl`, `MOVIE.dealWithData`, `flashserver`, `reconnect`, `reconnect_frame`; `myflashserver.pd` |
| Shape (mouse, keys) | `buffer` (`mouseDown`, `mouseUp`, `exitFrame`, `prepareDrag`, `rightMouseDown`, `mouseEnter`), `MOVIE.keyDown`, `thumbnail` |
| Shape → sound | `buffer.sendSpLoc`, `snapToPitch1`, `mute`, `reversesound`, `tooglelock`; `qsample.pd` (`[pd filterv]`, `trans`, `phasor~`, `tabread4~`, `*~`) |
| Shape look | `buffer.redrawImg`, `doselection`, `dragMarqueeToo`, `highliteRec`, `MOVIE.drawshape` |
| Movement paths | `buffer.exitFrame`, `stopMovement`, `MOVIE.stopall` |
| Edit area (quad) | `shapesDrawing` (all handlers), `vertexmenu`, `MOVIE.showVertexMenu`, `executeVertexMenu`, `doInfoField` |
| Quad → effects | `shapesDrawing.calcVertexValues`, `sendShape`, `MOVIE.toogleEffects`; `here_all_the_effects.pd`, `xxxflanger.pd`, `tremolo.pd`, `qvd.pd`, `qring.pd`, `qgain.pd`, `qslew.pd` |
| Region | `app:sample_lenghtSc`; `qsample.pd [pd conv]` |
| Sequence, BPM, sampling | `sequ`, `bpmScript`, `recLed`, `MOVIE.tooglesampling`, `setSequsOff`; `shell_main.pd` (`metro`, `mycounter`, `[pd sequstuff]`, `tabwrite~`), `qsample.pd [pd resetmyarray]` |
| Selection | `gotheframe`, `selectionScrpt`, `buffer.doselection`, `MOVIE.keyDown` (Ctrl+A) |
| Context menu | `contextmenu`, `MOVIE.showContextMenu`, `executeContextMenu`, `randomLocs` |
| Copy sound | `buffer.mouseDown` / `mouseEnter`, `waveShapeGraph`; `shell_main.pd [pd copyarrays]` |
| General palette | `ge_m:sample_lenghtSc` (pitch range), `volSlider`, `muteScr`, `effectsSndScr`, `pitchScr`, `flushSndScr`, `rec2diskSc`, `help_button`; `MOVIE.vol`, `toogleMute`, `tooglepitch`, `flushsound`, `toogleRecording`; `shell_main.pd [pd output]`, `rec.pd`, `[pd clearall]` |
| Presets, files | `pr_m` (`saveDisplayScr`, `loadDisplay`, `deleteDisplay`, `dispMenu`, `displayPatterns`, `MovieScript 2`), `MOVIE.saveNewPreset`, `loadPreset`, `deletecurrentpresetsounds`, `saveFile`, `saveFileAs`, `openFile`, `doNewFile`, `importSoundFile`; `qsample.pd` (`savesounds`, `soundfiler`) |
| GUI only (not ported) | `miawmove`, `minimiseScr`, `closewinScr`, `pullBarSc`, `pullDown`, `nothing`, `helpCloseScript`, `metronom` (never called), `buffersizefield`, `lapseFieldScript` (empty), `MOVIE.toogleVisibleSp`, `toogleMiaw`, `closemiaws` |
| Not used | `recordSndScr` (a "record" button that sends `vol 0`; not on the palette), Pd: `sampleplayer.pd`, `flanger.pd`, `reverb.pd`, `echo.pd`, `qdelay` output, `qsample` `loop` / `loopmode` / `toogleplay`, `loadsounds` |

---

## 5. Limitations of 2003 and a modern equivalent

| In 2003 | Why | Proposal |
|---|---|---|
| Two programs (Director + Pd) linked by an XML socket (`flashserver`), "sound ON/OFF", reconnect (Ctrl+R), audio buffer setting, Pd window shown/hidden | Director could not do DSP | one JUCE plugin / standalone: engine in-process, nothing to connect |
| Positions sent at the frame rate (30 fps), volume and speed applied as jumps (`*~` with floats) | control messages | everything on the **audio thread** (guide §6), parameters smoothed per sample (a few ms) |
| Movement / vertex paths recorded and replayed **one point per frame** | the frame was the only clock | record `(time, position)` pairs and replay them in real time on the audio thread (works with the editor closed and offline), with interpolation |
| Sample rate assumed 44.1 kHz in every formula | Pd patch | rates and lengths computed from the real sample rate; imported files resampled or read at their own rate |
| Mono output, input L + R summed, imported files: first channel only | Pd patch | keep mono buffers (as the original) and a mono-to-stereo output, or stereo buffers (question 9) |
| Pitch as a logistic curve `u / (1 − u)` over a 0…500 bar with no unit | a quick mapping in Pd | semitones: x linear in semitones between Pitch Range min / max (guide, default ±24?), optional pitch grid (question 6) |
| Volume curve in Pd units (`trans 10`) and levels in Pd dB (100 = unity) | Pd conventions | a gain curve in dB from the height (bottom = silent), master Vol in dB as the other apps |
| Effects in Pd dB: inaudible for half of each vertex's travel; delay without output; toggles that do nothing | prototype patch | the same parameters with useful ranges (wet / depth linear 0…1), see question 8 |
| BPM only from the app (drag the `120 bpm` text) | standalone performance tool | BPM in the panel; as a plugin, option to follow the host's tempo and transport (guide §6, question 4) |
| 8 fixed shapes, buffers and slots | fixed sprites and arrays | keep 8 (the sequence bar is a cycle of eight), or let the user choose (question 2) |
| Sounds saved per preset as `<preset>_<n>.wav`; session = the movie saved as `.shl`; FileXtra4 dialogs; paths with spaces fail | Director, Xtras | guide sessions (JSON) with the buffers written as WAV files next to the session; `juce::FileChooser` |
| Presets inside the movie (SETTINGS palette) | Director | guide sessions, optionally a list of snapshots inside a session (question 15) |
| Recording to disk (`writesf~`) in the app folder | Pd | guide **Rec WAV** (top bar, 24-bit, ~/Music/Shell) |
| Shape edit area and region bar fixed on the stage; dock of icons to catch moving shapes | stage layout | an editor card in the side panel (quad + Region), selection from the panel too (to be proposed after this analysis) |
| Keys held during a click (R, H, V, C), right-click menus drawn as text fields | Director | `KeyPress::isKeyCurrentlyDown` (with the guide's XQueryKeymap fix on Linux), `juce::PopupMenu` |
| Windows XP tuning note, audio buffer 68 ms | 2003 systems | gone (host / JACK buffers) |

---

## 6. Bugs and oddities in the original (to decide: copy or fix)

1. **Every `seq` message resizes all eight buffers** to their slot length: moving any slot (or loading a preset)
   truncates an imported sound in every buffer to `seq[n]` beats.
2. **Loading a preset gives longer slots than saved**: `loadPreset` calls `calculatevalue (y)` without subtracting
   the bar's top (35 px), so every slot gets +3.5 beats (the screenshots' `5 5 7 10 7 7 5 5` are slots saved at
   1 1 4 6 3 3 1 1). The demo WAVs were recorded with the longer values.
3. Loading a preset sends **nine** `sample n path` messages (n = 0…8); the ninth goes nowhere.
4. **A slot switched off resizes its buffer to 0**: its sound is lost (Pd keeps one sample).
5. **Changing the BPM does not resize the buffers** until the next `seq` message: buffer lengths and slot times no
   longer match (recordings cut short or with a gap).
6. **Locked buffers / slots that are off make the slot and buffer counters drift**: slot i then records into
   buffer j, whose length is `seq[j]`, not `seq[i]`; the next recording starts and retargets `tabwrite~` before the
   previous one is full, or leaves a gap. (The two counters are meant to be independent, owner 2026-12-29; only the lengths are the bug.)
7. After a recording or an import that changes the length, the **region length resets but its start does not**.
8. **Pitch off** puts every shape at the middle of the pitch range, which is the original speed only if the range is
   centred (it is not with the default bar 3…97: rate ≈ 1, but not with e.g. `220 to 275`).
9. At the left edge of the full pitch range the rate reaches 0 (the loop stops); at the right it reaches ×500.
10. The effects' **toggles do nothing**, `qdelay` is computed but not heard, and **vertex 4 vertical is unused**.
11. The levels in Pd dB make half of each effect vertex's travel silent (§3.6); the fixed gains (0.5 × 0.5 × 0.5)
    make a single shape at the top play at ⅛ of the sample's level before the master.
12. A single vertex's recorded path stores **stage** coordinates but is replayed as edit-area coordinates plus the
    edit area's offset (harmless only because the edit area sits at the stage's top left corner).
13. The vertex menu's **Start** does nothing (no handler).
14. Dragging a group: if one of the other shapes would leave the stage, the remaining ones stop following for that
    frame. The arrow keys move shapes without any limit.
15. **Ctrl + A toggles** the selection marks instead of setting them (marks and selection can get out of step).
16. Volume: Pd starts at 100 (unity) while the interface's `gVol` says 75; the menu levels skip 10 (0, 20, 30…).
17. The help says "Control + R and drag" to record vertex paths; the code uses **R** (Ctrl + R is "reconnect").
18. Stopping the sampler lets the buffer being written finish; hiding the sequence bar stops sampling.

---

## 7. Questions for the owner

1. **Material**: I have the Windows package "alpha 0.1 (23-9-03)" only. Is there anything else — a later version,
   a Mac version, a video of Shell being played, notes on how you used it (with drums)?
2. **Shapes / buffers**: keep **eight** fixed shapes, buffers and sequence slots (the original), or allow a
   different number?
3. **Sequence**: keep the eight slots of **1…12 beats** (the code says "compass" but it is a beat; or should a slot
   be counted in **bars** of 4 beats?), with right-click = slot off? Where: a strip on the field as the original, or
   a card in the side panel (eight vertical sliders)?
4. **Tempo**: own BPM (default 120) and, as a plugin, **follow the host's tempo and transport** when there is one?
   Should sampling start on the host's beat/bar?
5. **Sampling** is the heart of Shell. Keep its behaviour: Space starts / stops, round the eight buffers forever
   overwriting the oldest, locked buffers skipped? Fix the slot ↔ buffer drift (slot n always records into buffer
   n; a locked buffer makes its slot wait silently)? Input source as the guide's SAMPLING card (Input 1, 2, 1+2,
   with or without Shell's own output), with a "Start at" threshold? Mono buffers (as the original) or stereo?
   **Recordings in memory** (written to WAV only when a session is saved) rather than one file per pass, since
   Shell overwrites buffers continuously (the guide's SAMPLING card writes every recording to a file and has a
   1-minute limit)? This needs your decision because it departs from the guide.
6. **Pitch from x**: replace the logistic `u / (1 − u)` curve with **semitones, linear across the field**, between
   the guide's Pitch Range min / max (default ±12, ±24?), plus the Grid (Off / Cents / Scale / Harmonic)? Pitch
   and speed together as the original (tape), or keep the loop length and shift only the pitch?
7. **Volume from y**: bottom = silent, top = 0 dB, with a curve in dB (e.g. −60…0 dB linear in dB, close to the
   original's shape), smoothed?
8. **Effects from the quad**: keep **the same eight mappings** (1H tremolo rate, 1V tremolo depth, 2H flanger
   delay, 2V feedback, 3H LFO depth, 3V LFO rate, 4H flanger level), with **linear** depth / level (audible over the
   whole travel) and the same ranges (20 Hz, 30 ms, 30 Hz)? What should **4V** do (unused in the original): e.g.
   a low-pass filter, a dry/wet, or a reverb send? Keep the global **Effects on/off**? Any other effect you wanted
   ("Develop more interesting transformations" was the first item of the readme's to-do list)?
9. **Output**: the original is mono. Mono on both channels, or use something for stereo (e.g. pan from the
   shape's position is not possible because x is pitch; a stereo flanger, or stereo buffers)?
10. **Shapes on the field**: 24 px polygons drawn with 1 px lines in eight fixed colours (black, red, green, blue,
    grey, orange, sea green, violet) plus the "tail". Keep this look (larger, e.g. 32–40 px, filled lightly?) and
    these colours, or colours from the guide's palette? Selection frame per the guide, mute = faint, lock = icon,
    green frame while recording, the green line from slot to shape?
11. **Paths**: keep **recording a shape's movement** (R + drag) and **a vertex's movement** in the editor, replayed
    in a loop? The guide uses **R = Sampling** in every app, and Shell itself used **Space** for sampling. Proposal:
    Space = sampling on / off (Shell's main action, as the guide's "Space = play / stop"), R = sampling too (guide),
    and record a path with **Alt + drag** (or a "Rec path" switch in the panel). Or keep R + drag as the original
    and make R not the sampling key in Shell?
12. **H / V + drag** (constrain to horizontal / vertical) and **C + click → enter another shape** (copy sound):
    keep these keys, or Shift-drag to constrain and "Copy sound to…" in the context menu?
13. **Context menus**: keep the shape menu (mute, reverse, import, lock, snap to pitch 1, stop movement, stop
    vertex, restart shape, random shape, stop all, random locs) and the vertex menu (Reset, Stop; make **Start**
    resume a stopped path?)
14. **Buffers always looping** (also while being recorded, as the original), or silent until their first recording
    is complete?
15. **Presets**: drop them for the guide's sessions (one session = buffers as WAV + every setting), or keep a list
    of snapshots inside the session for live recall (as the SETTINGS palette)?
16. **Bugs in §6**: fix all of them (my proposal), or keep any on purpose?
17. **Plugin type**: Shell processes its input, so it would be an **audio effect** (VST3 / LV2 / AU effect with a
    stereo input) rather than an instrument; the Standalone uses the audio input. OK? MIDI: none in the original
    (the readme's to-do wanted "MIDI in … from a MIDI switch when playing drums"): add e.g. a MIDI note / CC to
    start / stop sampling, or later?
18. **Demo sounds**: the eight `newset0_*.wav` (drum-like loops, 2.5–5 s) could be the example session for tests and
    screenshots. May I put them (or synthetic sounds instead) in the repository?
19. **Repository**: `enrike/Shell` is empty (no `main`). When you say "sube", should I push an initial `main` with only
    README + LICENSE and the analysis on a branch, or do you prefer to create `main` yourself?
