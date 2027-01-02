# WireSampler (JUCE / C++)

**WireSampler** is a live looping sampler by [ixi audio](https://www.ixi-audio.net). The sound coming in (an
instrument, drums, a microphone) fills eight buffers in turn, each one a loop of a few beats at a common tempo,
round and round while you play. Every buffer is a small shape on a field: where you put it sets its pitch
(bottom–top) and its place in the stereo field (left–right), its size is its volume, and each of the points
(up to four) that you pull out of it adds a copy of the loop, later and at another pitch; its fill colour colours the sound. Shapes
can be dragged, and their movements recorded and replayed, so the loops keep changing by themselves.

![WireSampler: the field with the sequence bar at the top and the eight shapes, the shape, sampling and session panel on the right](docs/screenshot.png)

It is a new version of an ixi audio classic: **Shell**, made by ixi software in 2003 as a Macromedia Director
interface driving a [Pure Data](https://puredata.info) sound engine; this is a native rewrite of its field and
sound process in C++ with [JUCE](https://juce.com), with the user interface of the other ixi audio apps
([Slicer](https://github.com/enrike/Slicer), [Lauki](https://github.com/enrike/Lauki),
[StockSynth](https://github.com/enrike/StockSynth)). It runs as a standalone app and as a VST3 / LV2 / AU plugin
inside a DAW, on Windows, macOS and Linux.

### How it works

- **Shapes.** Eight shapes, each with its own stereo buffer that loops all the time. Bottom / top is the pitch
  (within the Pitch Range, −12…+12 semitones by default, tape style: pitch and speed together), left / right the
  pan, and the size the volume (mouse wheel over a shape, or Volume in the SHAPE card). A line under each shape
  shows where its loop is playing. Click selects, drag moves (the selected shapes move together), Shift + drag keeps one direction,
  right-click opens the shape's menu (mute, play it forwards, backwards or there and back, import a sound, copy it to another shape, clear it, protect it…), and dragging
  a shape with the right button (Ctrl + drag on a Mac) onto another copies its sound there. An audio file dropped
  on a shape goes into it (a selected shape: into the whole selection).
- **The points and their voices.** A shape starts as its loop alone. Pull a point out of its starting point, at the left, up to four: each one is another voice,
  the same sound later and at its own pitch. Up / down is its pitch, an octave each way from the shape's (on the notes of the scale, if there is one), and across is when it comes in,
  in beats: half way in the sound is half of it. A red line shows where the loop is, and a point sounds as it goes by. With a loop that begins on each beat or bar, points can fill its silence too:
  chords, canons and rhythms. The mouse wheel over a point is its volume; back on the starting point, it goes.
  All in the window at the top left of the field (**Q** hides it; the strip at its top moves it); double-click a shape to remove its points. The SHAPE card acts on the selected
  shapes, or on all of them when none is selected (its badge then says ALL SHAPES, in amber).
- **Fill and rotation.** The colour inside a shape (with its opacity) is a tone and a drive: dark = darker
  (low-pass), light = brighter (high-pass), saturated = soft clipping, the more opaque the stronger; the hue chooses the frequencies
  that stand out, from red = low to violet = high, and spreads the voices of the points left and right (red: not at all, cyan: the most). Turning a shape (Ctrl / Cmd + mouse wheel, or Rotation in the SHAPE card) moves its points round the middle, and each one sounds as
  where it gets to.
- **The first time**, the eight buffers hold the eight sounds of the original Shell, so Play already sounds. Sampling records over
  them; once cleared they do not come back by themselves.
- **Import** (SHAPE card, a shape's menu, or drop the file): WireSampler is a live sampler, and a file is another way to fill a shape's buffer. The next
  round of sampling records over it; **Protect** keeps it.
- **Detune** (SHAPE card): at random, up to ±100 cents around the shape's pitch, another one at every start and every repetition of its loop.
- **Movement.** Hold Ctrl (Cmd on a Mac) and drag a shape (or one of its points) to record the movement, which then replays in a
  loop, also with the window closed; **Speed** in the card replays it slower or faster, from ×0 (still) to ×2. **Clear movement** in the SHAPE card clears it for the selected shapes, or for all
  when none is selected. Esc never stops the sound or a movement: it cancels a drag, closes the help, leaves full
  screen or clears the selection, one thing per press.
- **The sequence bar** at the top of the field, as in the original: `sample →` starts and stops sampling,
  `120 bpm` is dragged up and down, and the eight slots are dragged down to make them longer (1–12 beats, or bars of 4 beats with the `beat bar` selector under the tempo);
  right-click switches a slot off. **S** (or Hide Sequence) hides it while sampling goes on.
- **Sampling** (R): on the next beat slot 1 records its length, and when it ends its sound goes to the first shape (a green line);
  then slot 2, to the next one, and so on until you stop it. Slots and shapes go round on their own, and a protected shape is
  skipped, so eight slots can feed one shape, or two slots the eight. A dot after the tempo lights up on each beat; the slot that
  records counts down its beats while a red bar falls from its number to its square. A shape keeps its sound until it gets the
  new one. Source: an input, WireSampler's own output or both; **Gain** sets the recorded level per source (the
  output starts at +11.8 dB, so sampling it again and again keeps the level).
- **Play / Stop** (Space). As a plugin, with **Sync to host** on, WireSampler follows the DAW's tempo and transport and
  its slots start on the song's beats.
- **Full screen** (V, F11 or the last icon of the top bar): only the field, for playing live or projecting; in a plugin the field fills the
  plugin's window. Esc (or V, F11) comes back without stopping the sound.
- **Pitch Grid.** Off, Cents, Scale or Harmonic, as in the other ixi apps: a dragged shape sticks to the grid, and with Scale or Harmonic the ones that stand still go to their nearest note. There are 16
  scales; Pelog's notes lie between the semitones.
- **Background image**: a score, a graphic score, a map or a photo behind the field, to play over it (Image in
  SETTINGS, or drop a PNG / JPG on the window). It is only seen; sessions link the file.
- **Sessions** store the shapes (with their fill and rotation), their movements, the sequence and the settings; the recorded buffers are written
  as WAV files next to the session, imported sounds and the background image are referenced by path. **save with sounds** puts everything in one `.ixisession` file, to keep or take to another computer. Four presets
  (1 Calm, 2 Rhythm, 3 Melody, 4 Extreme) are in the menu from the start: they keep your sounds.
- **Edit Paths** (E): the movement of the selected shapes, drawn on the field with a few points to drag; the timing stays.
- **Smooth loops** (SETTINGS, on at first): the end of a loop is fitted to its beginning, so a held tone goes on without a knock.
  Off, it is cut where it ends. It lasts the same either way.
- **Limiter** (SETTINGS, on at first): the output never goes over 0 dBFS. An amber label says how much it takes off; a
  lower Vol makes it go. The output is 3 ms late, on or off (a DAW compensates it).
- **Rec WAV** records what you hear to a WAV file. In a DAW, the main settings (Play, Sampling, BPM, Volume…) are
  automatable parameters.

Press **Help** in the app for the full description of every control and the shortcuts.

| Platform | Formats |
|----------|---------|
| Windows (x64) | Standalone (.exe), VST3, LV2 |
| macOS 10.13+ | Standalone (.app), VST3, AU, LV2 (universal arm64 + x86_64) |
| Linux (x86_64, glibc 2.35+) | Standalone (ALSA / JACK), VST3, LV2 |

## Download

Tagged versions are published under *Releases* (`WireSampler-vX.Y.Z-<Linux|macOS|Windows>.zip`); test builds are under
*Actions* → run → *Artifacts*. Each package has the folders `Standalone/`, `VST3/`, `LV2/` (and `AU/` on macOS),
plus this README and the license.

## Install

WireSampler is an audio effect: put it on an audio track (or on a bus fed by a send) and rescan plugins in your DAW. It
records that track's sound; what you hear from it is the loops, never the input itself.

- **Linux:** run `Standalone/WireSampler` (if it does not start after downloading from *Actions*, make it executable:
  `chmod +x Standalone/WireSampler`). Copy `VST3/WireSampler.vst3` to `~/.vst3/` and `LV2/WireSampler.lv2` to `~/.lv2/` (or
  `/usr/lib/vst3/`, `/usr/lib/lv2/` for all users).
- **Windows:** run `Standalone/WireSampler.exe`. Copy `VST3/WireSampler.vst3` to `C:\Program Files\Common Files\VST3\` and
  `LV2/WireSampler.lv2` to `%APPDATA%\LV2\`. The files are not signed: SmartScreen may warn the first time
  (*More info* → *Run anyway*).
- **macOS:** drag `Standalone/WireSampler.app` to `/Applications`, copy `VST3/WireSampler.vst3` to
  `~/Library/Audio/Plug-Ins/VST3/`, `AU/WireSampler.component` to `~/Library/Audio/Plug-Ins/Components/` (Logic,
  GarageBand…) and `LV2/WireSampler.lv2` to `~/Library/Audio/Plug-Ins/LV2/`. The builds are not notarized yet, so macOS
  says it "cannot be opened" or "is damaged", and a DAW may fail to load the plugins: remove the download
  quarantine once, in Terminal, then rescan the plugins:
  `xattr -dr com.apple.quarantine /Applications/WireSampler.app ~/Library/Audio/Plug-Ins/VST3/WireSampler.vst3 ~/Library/Audio/Plug-Ins/Components/WireSampler.component ~/Library/Audio/Plug-Ins/LV2/WireSampler.lv2`
  (on macOS 15 Sequoia and later, right-click > Open no longer opens an unsigned app: use the command above, or
  *Open Anyway* in *System Settings → Privacy & Security* after the first try).

The Standalone uses the system's default sound card and microphone until you choose others in *Options > Audio/MIDI
Settings* (on Linux, JACK if a server runs).

## Building

Requirements: CMake ≥ 3.22, a C++17 compiler (VS 2022, Xcode 14+, GCC 11+ / Clang 14+).
JUCE 9.0.6 is downloaded automatically. To use your own checkout: `-DJUCE_DIR=/path/to/JUCE`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

Results end up in `build/WireSampler_artefacts/Release/{Standalone,VST3,AU,LV2}`.
For a universal macOS build add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.

On Linux, install first:

```bash
sudo apt install libasound2-dev libjack-jackd2-dev libx11-dev libxext-dev libxinerama-dev libxrandr-dev libxcursor-dev libxcomposite-dev libxrender-dev libxi-dev libfreetype-dev libfontconfig1-dev lv2-dev
```

Tests (engine at 44.1 / 48 / 96 kHz, processor + editor, sampler, sessions, plugin state, editor snapshots,
robustness — host bypass, a mono output, Rec WAV, a damaged file header, loading cancelled — and the built VST3 /
LV2 loaded by a test host):

```bash
ctest --test-dir build -C Release
scripts/run-gui-tests.sh ctest --test-dir build   # on a headless Linux box (needs xvfb and openbox)
scripts/asan-build.sh                             # the tests with AddressSanitizer + UndefinedBehaviorSanitizer
scripts/tsan-build.sh . build-tsan shell_plugin_tests   # the plugin test with ThreadSanitizer
scripts/full-screen-check.sh openbox <Standalone/WireSampler> WireSampler out/   # full screen with a window manager (or kwin)
```

## Building on GitHub (Windows / macOS / Linux)

`.github/workflows/build.yml` (tab **Actions**; the binaries are under **Artifacts** of each run) builds only
when needed: a push to a work branch builds the Linux Standalone; `v*` tags and manual runs ("Run workflow")
build every format on the three platforms and run the tests and pluginval on each. Pushes to `main`, pull
requests and documentation-only changes build nothing.

To publish a **Release** with one zip per platform (Standalone, VST3, LV2 and AU on macOS, plus `LICENSE` and
this README), create a tag `vX.Y.Z` on `main` (equal to the version in `CMakeLists.txt`), either on the web
("Draft a new release") or from a terminal:

```bash
git tag v0.1.0 origin/main
git push origin v0.1.0
```

The binaries are not code-signed: on macOS run `xattr -dr com.apple.quarantine <file>` the first time (see
Install). Right-click > Open is no longer enough on macOS 15 (Sequoia) and later: there the app is allowed with
*Open Anyway* in *System Settings → Privacy & Security*.

## Code structure

| File | Contents |
|------|----------|
| `plugin/Source/dsp/ShellEngine.*` | Audio engine (audio thread, no GUI): clock, the eight buffers and their players, the copies of the loop that the points are, fill tone / drive, the sampler, movement paths |
| `plugin/Source/Model.*` | State and logic on the message thread: shapes, selection, sequence, buffers, sessions, plugin state |
| `plugin/Source/PluginProcessor.*` | Parameters, the host's tempo and transport, plugin state, Rec WAV |
| `plugin/Source/PluginEditor.*` | Layout, keyboard, file dialogs, drag and drop |
| `plugin/Source/ui/FieldComponent.*` | The field: shapes, sequence bar, pitch guides, selection, paths, menus, tooltips |
| `plugin/Source/ui/QuadEditor.h` | The window of a shape's points, over the field |
| `plugin/Source/ui/InspectorComponent.*` | Right panel: SAMPLING / SHAPE / SESSIONS / SETTINGS (with the background image rows) |
| `plugin/Source/ui/TopBar.*`, `ui/HelpOverlay.*` | Top bar (Play / Stop, state, meters, Vol, Rec WAV) and the help |
| `plugin/Source/StandaloneApp.cpp` | Custom standalone app: Options only has the audio settings; JACK on Linux when a server runs |
| `plugin/Source/ixi/` | Shared parts from [ixi-juce-guide](https://github.com/enrike/ixi-juce-guide) (look, background image, sessions, pitch grid and scales, toasts, region editor, limiter, sound card, standalone window), copied unchanged |
| `presets/`, `scripts/make-presets.py` | The four presets and the script that writes them |
| `plugin/tests/` | Engine tests, processor + editor tests, VST3 / LV2 test host; `data/newset0_*.wav` are the original's demo sounds (in the app as FLAC, `plugin/Resources/sounds/`) |
| `docs/` | `ORIGINAL.md` (analysis of the Director + Pd app), `DESIGN.md`, `DECISIONS.md`, `STATUS.md` (read first), `macos-signing.md` |

## Differences from the original

* The Director app's interface is not ported: the panel, top bar, sessions, sampling settings and help follow the
  other ixi audio apps. The field looks as in the original: the eight shapes are the polygons with their "tail" in
  the original's colours, and the sequence bar sits at the top of the field as before.
* The **field** is the whole window, not a fixed 800 × 600 stage: positions are relative to it.
* **Sound**: stereo buffers and a stereo output (the original was mono); everything runs on the audio thread with
  short fades and a crossfaded loop, so there are no clicks when a loop wraps, a shape is muted or a buffer
  changes. The original's flanger and tremolo are gone: each point
  of a shape is a copy of the loop instead, and the fill colour (tone and drive) and the rotation are new. Pitch in semitones with an adjustable range and the
  common pitch Grid, on the vertical as in the other ixi apps; left–right is now the pan, and the volume (a cubic
  curve) is the shape's size.
* **Sampling**: the slots and the shapes go round independently, as in the original, and skip off slots and protected shapes without
  drifting, the slots start on the beat (the host's beat in a DAW), and changing a slot or the BPM no longer
  resizes every buffer.
* **Movements** are recorded with their timing and replayed in real time on the audio thread (the original
  stored one point per Director frame), also with the window closed and when rendering offline.
* **Keys**: Space plays / stops, R starts / stops sampling, Ctrl + drag records a movement, Shift + drag keeps one
  direction, Ctrl / Cmd + A selects all (it toggled the marks before), Esc clears the selection (it never stops anything), G hides the
  guides, S the sequence bar, H the help; the mouse wheel sets the volume, Ctrl / Cmd + wheel the rotation.
* Presets become sessions (`.json` files with the recorded buffers as WAV files next to them).
* The other bugs of the original listed in `docs/ORIGINAL.md` §6 are fixed (a preset loaded longer slots than
  saved, an off slot lost its sound, the vertex menu's Start did nothing, a dragged group could stop following…).
* Runs as a plugin: the DAW project saves the shapes, their movements, the sequence and the buffers.

Before distributing, review `COMPANY_NAME`, `BUNDLE_ID`, `PLUGIN_MANUFACTURER_CODE` / `PLUGIN_CODE` and `LV2URI`
in `CMakeLists.txt`.

## License

Copyright (C) 2026 ixi audio (www.ixi-audio.net)

WireSampler is free software: you can redistribute it and/or modify it under the terms of the
**GNU General Public License** as published by the Free Software Foundation, either
**version 3** of the License, or (at your option) any later version. See [`LICENSE`](LICENSE).

WireSampler is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

Third-party code used by the builds keeps its own license:
JUCE 9 (AGPLv3 or commercial JUCE license — the AGPLv3 is compatible with the GPLv3),
the VST3 SDK (MIT), and the LV2 headers (ISC). The demo sounds in `plugin/tests/data/` come from the original
Shell by ixi software.
