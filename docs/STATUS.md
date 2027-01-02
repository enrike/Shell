# Status (handoff between Claude sessions)

Updated at the end of each session. Read it after CLAUDE.md, docs/DECISIONS.md, docs/ORIGINAL.md and
docs/DESIGN.md.

## Next session, start here (2026-12-30)

- `metronome` is merged into `main` (PR 9, 9aee275, 2026-12-30), tried by the owner; ctest with g++ 13 and g++ 11 and `scripts/asan-build.sh` clean. The Smooth loops switch
  came after the build they tried.
- `edit-path` (Edit Paths, DECISIONS) is merged into `main` (PR 10, 9c65ade, 2026-12-31): the owner tried the build of 4f3549a, all OK, Smooth loops too; all the tests clean. No
  second part.
- `copies` is merged into `main` (PR 12, 97a1524, 2026-12-31): each vertex of the square is a copy of the loop, and the three effect modes are out (DECISIONS "Only Copies", DESIGN §3).
  The owner tried the build of b250210, all OK (the rotation and the four new presets too); all the tests clean.
- `guide-rows` is in `main` (PR 11, 9fde674, 2026-12-31), with `field-edge` in it: the owner tried the build of 7055e78 (run 52866687261), all OK; all the tests clean. A shape goes out of
  the field a quarter at most, and its line is over it when there is no room under it (DECISIONS); the guide's rows 39, 40, 42 and 43 (SAMPLING moves but does not fold).
- `points` is merged into `main` (PR 13, 8e97a63, 2026-12-31), with `after-copies` in it: shapes of 0 to 4 points, the rotation that moves them, the fill's hue as a resonance, Random Colour, SAMPLING first,
  Ctrl + drag instead of M. All the tests clean (g++ 13, g++ 11, asan). **macOS and Windows have not been built since**: only a manual run or a v* tag does it.
  The guide's session has been told of SAMPLING first and of the held letters.
- **CPU** (owner, 2026-12-31: 100 % on their laptop, all still; their build, window size and pitch range not known yet): the whole field was drawn 30 times a second. Standalone under Xvfb + JACK
  dummy, eight shapes playing, still: drawing 13 -> 8 % of a core at 1280x960 and 27 -> 9 % at 2560x1600 (5 % when stopped); the audio 4 % without points, 7-10 % with random ones. The engine alone:
  a fill adds some 8 %, eight shapes at +36 st 18 %, with four points each some 50 %. In `points`.
  The owner's laptop (ThinkPad T480) with d3ecb83: still 77 %, low notes, four points and fills, and the sound breaks up. The engine alone does not click there (looked for in 20 s loops at six pitches): it does not
  arrive in time. So: the fill does both channels at once with a quicker tanh (`dsp/Stereo.h`), the copies' places are looked at every 8 samples, and the panel no longer lays itself out 15 times a
  second. Their case: engine 19-24 -> 8 % of a core, its worst block of 64 samples 77 -> 45 %; drawing 8 -> 5 %, stopped 5 -> 1 %. The owner: the sound no longer breaks up on the laptop (build of ea13085); how much CPU it takes there, not said.
- **Recordings that were lost, fixed** (2026-12-31): a state's recordings are written in the background, so another instance given that state at once (a track duplicated in a DAW) found no file, and
  closing Shell right after dropped the ones not written yet. Now it waits for them (`FilesOnTheWay`, `Model::writer`). It was what failed now and then in "first time: the state brings back the sounds inside by name".
- **The fill's hue as a resonance** (2026-12-31, heard by the owner in the build of ea13085: its strength is right): red = low, violet = high. They heard no difference between pure red and pure green when the hue only spread the copies.
  Its strength: `PEAK_*` in ShellEngine.cpp. The spread stays with it.
- `after-points` is merged into `main` (PR 14, cb7fa53, 2027-01-01): the points' window can be moved, no Effects on / off. Tried by the owner (build of run 53063796776), all OK; all the tests clean (g++ 13, g++ 11, asan).
- `note-height` is merged into `main` (PR 15, 0f80805, 2027-01-01): still shapes go to their note (DECISIONS). The owner tried the build of run 53109802709: all OK; all the tests clean (g++ 13,
  g++ 11, asan). The guide's session has been told.
- `mirror` is merged into `main` (PR 16, 25dfd2c, 2027-01-01): Forward / Reverse / Mirror (DECISIONS), and the points' window no longer runs away while it is dragged. The owner tried the build of run
  53112180801: all OK; all the tests clean (g++ 13, g++ 11, asan). A component that moves under the pointer keeps the place it was taken by itself: `getMouseDownPosition()` is given in its coordinates
  as it has moved, and only real events show it (the test in case 23).
- `overdub` is merged into `main` (PR 17, 4052607, 2027-01-01): sampling that adds (DECISIONS). The owner tried the build of run 53117463728: all OK; all the tests clean (g++ 13, g++ 11, asan).
- A Rec WAV of the owner's that Telegram called empty (2027-01-01) is a good file (24 bits, 48 kHz, 47 s): it was their Telegram, nothing to change here.
- `scenes` is merged into `main` (PR 18, 3cb7456, 2027-01-01), with `undo-chance` in it: the SCENES card, Undo for the last recording, Chance, silence while the app opens (DECISIONS). The owner tried the
  build of run 53128792336: all OK; all the tests clean (g++ 13, g++ 11, asan). macOS and Windows not built since `points`.
- The owner (2027-01-01) finds that it is all getting complicated: nothing new until they ask for it. They will use Shell for some days and see what is too much.
- `scenes-alone` (branch, not merged, on the owner's word): the scenes change by themselves every so many bars. Done and tested, kept there in case they miss it.
- `chance-points` is merged into `main` (PR 21, ff4ce74, 2027-01-01): Chance only for the points; the points flash when they begin to sound, in their window and on the field; the values of a point while it is dragged (DECISIONS).
- `keep-recordings` is merged into `main` (PR 22, 833559b, 2027-01-01; this repository's session is now session_01UHj6Kb9EHdyBfrYHToAMb5): the faults 1 to 7 and 11 of docs/AUDIT.md (DECISIONS, DESIGN §7). Nothing new on the
  screen but the messages. The owner tried the build of f5181fb: all OK; all the tests clean (g++ 13, g++ 11, asan). `SHELL_ONLY=recordings` runs only those tests (half a minute).
  The state of every second, with long movements, eight scenes and four such sessions in the list (12 MB): 550 -> 4 ms; the first one after the list changes still takes those 550.
  To ask the owner some day: who cleans `Music/Shell/state` and the old recordings beside the sessions. Nothing deletes what a project or a session may be naming.
- `window-modes` is merged into `main` (PR 23, 9fa0690, 2027-01-01), with `window-line`, `window-beats`, `shape-card` and `voices-once` in it: the points' window measures the sound in beats, with a playhead, and follows Mirror, Beat and
  Bar; a point sounds once as the loop goes by it; the SHAPE card in parts, POINT VOICES and MOVEMENT (DECISIONS, DESIGN). The owner tried the build of 5fb7dc9: all OK; all the tests clean (g++ 13, g++ 11, asan).
  macOS and Windows not built since `after-loops` (Windows) and `points` (macOS).
- `help-scenes` is merged into `main` (PR 24, fcca69f, 2027-01-01): the help rewritten in the order of the card, and the SCENES card hidden for now (owner; `InspectorContent::withScenes`, IDEAS). Tests clean (g++ 13, g++ 11, asan).
- `session-sounds` is merged into `main` (PR 25, 12d1159, 2027-01-01), with `tidy-recordings` in it: old recordings go to the trash, and save with sounds, the guide's `.ixisession` (DECISIONS). The owner tried the build of 4d32614: all OK; all the tests clean (g++ 13, g++ 11, asan of the plugin).
- Not decided: whether the recorded movements of the points are needed, or only up and down (owner's doubt; they stay meanwhile).
- The sanitizers' engine tests take some 10 minutes for each sample rate since `testVoicesRegion`: run the three at once.
- The other points of the audit (8, 9, 10, 12 to 21) only if the owner asks.
- Another name for the app: an idea of the owner (IDEAS). "Constellations" is taken by other music programs (Factor8, Dead Robot, ejarzo).
- `after-loops` is merged into `main` (PR 20, e9fa523, 2027-01-01): Chance with several shapes selected (only the one shown took it), the lines of a shape do not cross, a manual build of one system only, and what Windows needed
  (the help in two literals, a capture, the tests' processors on the heap). macOS not built, the owner does not want it now. All the tests clean (g++ 13, g++ 11, asan).
- `loops-in-time` is merged into `main` (PR 19, 8246575, 2027-01-01): Free / Beat / Bar for each shape (DECISIONS). Merged on the owner's word, given before the Linux build (run 53131187977) had
  finished, so they may still find something; all the tests clean (g++ 13, g++ 11, asan). macOS and Windows not built since `points`: needed before v0.1.0.
- Ideas of 2027-01-01 in `docs/IDEAS.md`: sessions in one file.
- Proposed, not answered: joining the points in an order that avoids crossings.
- A high tone in a WAV of theirs (2026-12-31) was in the recordings: the same three partials at three pitches, some 8 kHz with 100 Hz at its sides. Not Shell's.
- Ctrl + drag records a movement (DECISIONS): the owner confirms that it works with their trackpad (2027-01-01).
- **Muted shapes stay as they are** (owner, 2027-01-01, after looking at them calmly; they had seemed hard to see). `MUTED_ALPHA` is 25 %, and the box of a shape is drawn at 45 % of that: some 11 %.
- Not needed (owner, 2026-12-31): controls for how many slots and shapes there are; Mute, Protect and a slot's right-click do it.
- **A low sound that comes in after many seconds** (owner's Rec WAV, 2026-12-31) is no effect's: it sounds with Effects off too. It measures as a second voice: a recorded note
  with the same fundamental as the loop's, 66.2 st under it. With the recording's hum taken as 50 Hz, the loop is at +30.2 st and the low sound at -36.0, the bottom of the field, some
  28 % from the left by its pan. A sound of 2 or 3 s lasts 20 s there, mostly under what is heard. The owner confirmed it:
  there was a shape at the bottom edge. Not a bug: hence `field-edge`.
- **Then v0.1.0**, only when the owner asks: the pending points further down.
- To think about with the owner: `docs/IDEAS.md`. A menu or card for the imported sounds was also left for later (owner: "to think about before going on").
- How the owner works: ask before every merge; push without asking what was clearly decided and is theirs to try (CLAUDE.md, 2027-01-01); they only test on Linux; chat in Spanish, everything in the project in English.

## Where things are (2026-12-21)

- Port of Shell (ixi software, 2003: Macromedia Director 8.5 interface + Pure Data engine) to JUCE following
  https://github.com/enrike/ixi-juce-guide.
- GitHub repo `enrike/Shell`: `main` has everything up to `session-presets` (merged 2026-12-25).
- Branch `original-analysis` (local): `docs/ORIGINAL.md`, `docs/DECISIONS.md`, `docs/DESIGN.md`, `CLAUDE.md`.
- Branch `first-version` (local, from `original-analysis`): **v0.1.0 built as in `docs/DESIGN.md`**:
  - `dsp/ShellEngine`: clock (own BPM or the host's), eight stereo buffers handed over without allocating on the
    audio thread, players (Hermite, region, crossfaded loop, reverse, pitch from x, gain from y), tremolo + flanger
    from the quad, the beat-synced sampler round the eight buffers, movement and vertex paths replayed on the
    audio thread.
  - `Model`: shapes, selection, sequence, buffers (import, copy, peaks), sessions (buffers written as WAV next to
    the session), plugin state (memory-only buffers written to `Music/Shell/state/<instance>/`).
  - UI: field (shapes, sequence bar centred at the top, guides, selection, paths with M + drag, menus), panel
    (SHAPE with the quad editor and region, SAMPLING, SETTINGS & SESSIONS), top bar, help.
  - Tests: engine (70 checks at 44.1 / 48 / 96 kHz), plugin (processor + editor, keys, mouse, sampler, sessions,
    state, Rec WAV, drop; writes `editor.png` / `editor@2x.png` / `editor_dark.png` when given a folder), host
    (VST3 + LV2 in a JUCE host). All pass; also built with g++-11.

- 2026-12-18, owner's review of the first build (on `first-version`): pitch on the vertical with Lauki's guides,
  x = pan, volume = the shape's size (mouse wheel, Volume slider), a playhead under each shape, smaller sequence
  bar text (DECISIONS, "Owner's review").

- 2026-12-18, second round of the owner's review (on `first-version`, **engine, model and UI done**, local
  commits, not pushed). Decisions:
  - Three effect modes per shape, chosen per shape; the quad's 8 values (1H..4V) mean something else in each:
    **Flanger + Tremolo** (as before), **Filter + Delay** (LP, resonance, HP, LFO depth / rate on the filter,
    beat-synced ping-pong delay time / level / feedback), **Granular / Stutter** (beat-repeat slice and
    probability, grain size / density / position spread / pitch spread / level / reverse probability).
    `EffectMode`, `kEffectIds` {"flanger","filterdelay","granular"} and `kEffectParamNames` in `ShellEngine.h`.
    An untouched square is exactly dry in every mode. Switching mode fades the voice out and in (5 ms).
  - **Fill colour** of the polygon's inside drives the sound: HSL lightness -> tone (dark = low-pass, light =
    high-pass, none / mid grey = neutral), saturation -> drive (soft tanh), both scaled by the fill's alpha; hue
    does nothing (`ShellEngine::fillSound (L, S, alpha)` -> tone, drive in `ShapeTable`).
  - **Rotation** of the shape (-180..180 deg) is the effect's speed: `speedFor (rot) = 4^(rot/180)` multiplies
    the LFO / grain rates (`ShapeTable::rotation`). Rotate with Ctrl/Cmd + mouse wheel and a Rotation slider.
  - **Hide Sequence (S)**: S key and a button next to "Clear all buffers"; the bar is neither drawn nor clickable
    while hidden; sampling keeps going.
  - Engine and engine tests (84 checks at 44.1 / 48 / 96 kHz, block-size independence and no-allocation with
    all modes) are committed; ctest 5/5 with g++ and g++-11.

- Second round, model + UI (2026-12-18):
  - `Shape`: `effect`, `fill` (Colour with alpha, transparent = none), `rotation`; `Model::pushShape` writes the
    engine's effect, tone / drive (`fillSound` with the fill's HSL lightness / saturation and alpha) and rotation.
    `Model::targetsFor (i)`: the shapes an edit of shape i applies to (every selected one when i is selected).
  - Sessions / state: per shape `effect` (id), `fill` (`#aarrggbb`), `rotation`; settings `sequenceVisible`.
    New session resets them; reset to default shows the bar again.
  - Field: the fill drawn inside the quad, the shape drawn turned (selection frame, record frame, padlock and hit
    area follow it); Ctrl / Cmd + wheel rotates (90° per wheel unit, Shift 18°; every selected shape when over a
    selected one); shape menu: effect submenu; tooltip with fill, rotation and the mode's values; the bar hidden
    with S (not drawn, not clickable, sampling goes on).
  - SHAPE card: Effect ComboBox + Fill swatch (ColourSelector with alpha + No fill in a CallOutBox; right-click =
    no fill) on one row, the quad editor at 132 px with the fill and a tooltip per mode, Rotation slider
    (double-click 0), buffer length + name next to Import; shape buttons show the fill. SAMPLING card: Clear all
    buffers | Hide Sequence (S). Panel 913 px of 916 at 1280 × 960.
  - Help, README, DESIGN, DECISIONS ("Second round…") updated; `docs/screenshot.png` regenerated.
  - Plugin tests: Effect menu (shown / selected shapes), fill → tone / drive (white, half-black, red, grey, swatch
    right-click), Ctrl + wheel (+ Shift, selected shapes), Rotation slider, clamping, turned hit area, S key and
    button text, sample → ignored while hidden, state and session round trip of the new keys, new session.
    ctest 5/5 with g++ and g++-11.

- 2026-12-21, Slicer's code review applied (owner's OK; details in DECISIONS, "Slicer's code review…"): host
  bypass = silence; mono output = the downmix on channel 0; Rec WAV with no frames leaves no file ("Nothing was
  recorded."); loading in 1M-frame chunks, cancellable, `std::bad_alloc` caught; `StyledButton` repaints only on
  change and the field / quad editor / shape thumbnails do not repaint while idle; master gain settles exactly;
  macOS Sequoia text for the Release notes in `docs/macos-signing.md`. Robustness tests (plugin: Rec WAV format and
  frames, empty Rec WAV, bypass, mono output, a FLAC header claiming 5 h, loading cancelled; engine: mono
  downmix, master settled). `scripts/asan-build.sh` (ASan + UBSan) found a real read past a path in
  `ShellEngine::pathAt` (double vs float time at the last point): fixed, with a regression test. ASan + UBSan and
  TSan (plugin test) clean; ctest 5/5 with g++ and g++-11. Note: `scripts/tsan-build.sh` (guide template) runs
  `<build>/<target>`, which misses a `juce_add_gui_app` test (it lives in `<target>_artefacts/RelWithDebInfo/`):
  run it by hand as in README, and tell the guide.

- 2026-12-21, owner: **M + drag** (hold M) records a movement instead of Alt + drag (Linux window managers take
  Alt + drag). Alt does nothing now; the editor consumes M so hosts do not get it. Help, tooltips, top bar hint,
  README, DESIGN, DECISIONS updated. `FieldComponent` / `QuadEditor::recordKeyDown` (default
  `recordMovementKeyDown()` in `HeldKeys.h`, the X server's key state on Linux) lets the tests hold M.
- 2026-12-21, owner: with several shapes selected, the SHAPE card and the shape menu change all of them (as Lauki;
  details in DESIGN §Model). Before, only effect, fill, rotation, volume and import did.
- 2026-12-21, owner: the fill's **hue** is the effect's stereo phase (option 1 of two; DESIGN §3):
  `ShellEngine::stereoFor (hue, S, alpha)` -> `ShapeTable::stereo` (-1..1 × π), the right channel's flanger,
  tremolo and filter LFOs at that phase, grains balanced in ±|stereo| in Granular. Shown in the shape's tooltip;
  help, swatch tooltip, README, DESIGN, DECISIONS updated; engine and plugin tests.
- 2026-12-22, owner: the guide's three new item rules (ixi-juce-guide §3, branch `object-menu`, from SpinDrum):
  the shape menu opens at mouse up ("N shapes" header for a selection; a shape outside the selection is selected
  first; effect ▸ moved up with the sound items); right-button drag copies a shape's sound (buffer, region,
  reverse) to another shape or to the selection (`FieldComponent` `Drag::Sound`, `Model::soundTargets`,
  `copySound (from, set)`; Esc cancels); audio files dropped on a shape go into it or its selection, ringed with a
  "Drop here" label (`ShellEditor::fileDragMove` / `dropTargetsAt`). SpinDrum told that Shell records with M + drag.
- 2026-12-22, owner (rule from SpinDrum, guide §3): at least three numbered pitch references always in view
  (`pitchLabelStepCents` in `dsp/PitchGrid.h`, as SpinDrum's): ±12 now shows -6, 0, +6 (before: every 1-2 st), a
  1-semitone range every 10 cents (before: no number). Engine test over many ranges; plugin test snapshots
  `pitch_narrow_cents.png` / `pitch_narrow_scale.png`.
- 2026-12-24, owner (Circles' proposal, guide §6 branch `sampling-gain`): SAMPLING **Gain** under Source, per
  source, -24..+24 dB (`Params::recGainDb`, `Model::recGains`, plugin state `recGainDb_<source>`), before the meter
  and Start at. Shell output loses 11.84 dB a round; default +11.8 dB there, 0 dB on the inputs; four rounds:
  -0.15 dB (engine `testSamplingGain`). Pre-existing bug found by the new state test: numbers in the plugin state
  come back from XML as text and `num()` rejected them, so **Start at** was never restored (`stateNum`).
- 2026-12-24, owner (guide §3 / §12, from Circles): **full screen** with V, F11 or the top bar's Full Screen
  (`ShellEditor::setFullView`; kiosk in the standalone, tried under Xvfb; the field fills a plugin's window);
  Esc leaves without stopping anything; "Exit Full Screen" near the top. Not tried with a real window manager,
  macOS or Windows yet. Guide's "Mute and Lock on one line" reviewed: Shell already has them in one row of buttons.
- 2026-12-24, owner (guide §5 "Presets"), branch `session-presets` (from `first-version`): the four presets
  (`presets/*.json` from `scripts/make-presets.py`, in the binary); the guide's `SessionStore.h` and `SessionRow.h`
  copied unchanged (`showReset` gone; new session's tooltip via `setNewSessionTooltip`); a shape without `buffer`
  keeps its sound, a preset without `image` keeps the background image; toast "Preset "1 Calm" loaded." (+ "Load
  a sample to hear it." with nothing loaded); the plugin state's session list via `SessionStore::toState`. Plugin
  tests (the guide's list; peaks with the eight demo sounds -7.9 / -4.2 / -6.2 / -2.3 dBFS).
- 2026-12-24, owner (guide §3, from Circles): **background image** in SETTINGS (Image: Load Image / name / x; Amount
  35 %; Fit Stretch | Crop), PNG / JPG dropped on the window, drawn into the field's cached layer under the guides;
  sessions keep a reduced copy (data URL), the plugin state each image once by id; reset to default and new session
  remove it; help says what it is for (a score, a graphic score, a map, a photo). SETTINGS now starts closed (the
  panel fits at 1280 x 960). Plugin tests; snapshot `background_image@2x.png`.
- 2026-12-24, owner (guide §3 / §5, from Circles): SESSIONS and SETTINGS are two cards that fold (title line,
  triangle; badges with the session's name and the grid / scale when closed; plugin state); SAMPLING always open;
  `reset to default` the last row of SETTINGS. The SHAPE card shows the colours of 1-3 selected shapes before its
  title. Quad editor 124 px so that the panel still fits (915 / 916 px). Plugin tests; snapshot `colour_chips@2x.png`.
- 2026-12-24, owner (via the "header spacing" session): the top bar's "www.ixi-audio.net" text is gone; the ixi
  logo is the link (`ixi::ui::LogoLink`, copied from the guide's template), as in the other apps. Full Screen now
  stays down to ~1163 px wide (was ~1273). Below ~1063 px the controls still cover the logo and title (not changed).
- 2026-12-24, owner (Slicer's fixes, guide #38): the guide's `FullScreen.h` / `.cpp`, new `MaximiseButton.h` and
  `StandaloneApp.cpp` (Shell keeps the input unmuted), `scripts/full-screen-check.sh`; a held V does not toggle.
  Passes the check under openbox and KWin. Not tried on macOS, Windows or with several monitors.
- 2026-12-24, owner (guide §3 #36 / #37, from Circles): the SHAPE card acts on the selection, or on ALL SHAPES
  (amber badge) when none is selected; relative Volume of several, mixed toggles unlit, mixed Effect empty; square,
  region and buffer line disabled with none selected; Import / drops off the shapes with none selected go to all
  eight; right-click on a card shape button selects it first. Plugin tests; snapshot `all_shapes@2x.png`.
- 2026-12-21, bug found by those tests: the message thread told buffers apart by pointer + version, but a freed
  buffer's address comes back in a new one (ABA) with the same version, so a recording could keep the imported
  file's name and, worse, a session save could take it for that file and not write it. `BufferData::id` (unique
  per process) replaces the pointer in `BufferInfo`, the peaks cache and the timer; `Model::nameIfRecorded` names
  a buffer "recorded" also when a state / session save writes it before the timer saw it.
- 2026-12-25, owner (guide dca044f, eight points), branch `session-presets`: templates copied unchanged
  (`SessionStore.h`, `SessionRow.h`, `Toast.h`, `IxiUiKit.h`, `BackImage.h`, `PitchGrid.h`, `tsan-build.sh`); the
  background image **linked**, not copied (DESIGN §5); sliders pixel by pixel; the 16 scales; error toasts in red; a
  click on an empty part of the panel gives the keyboard to no menu (plugin test with real clicks and arrows in a
  window, Linux only: it fails without the fix); Pitch Range drawn by the shared look (`ShellLookAndFeel` is gone).
  Help, README, DESIGN, DECISIONS and the screenshot updated. ctest 5/5 with g++ 13 and g++-11; `scripts/asan-build.sh`
  clean. Not tried on macOS or Windows.

## Next

Guide: 0d4a90c (branch `wiresampler`, 2027-01-02; `templates/scripts/check-guide.sh`: in line)

Where this stopped (2026-12-25): `session-presets` is merged into `main` (fb3b824). The full build of `main` passed on
Linux, macOS and Windows with tests and pluginval (run 51841948537). Then branch **`esc-keyboard`** (from `main`; guide
§10, found by GrainBox): after Esc the shortcuts were dead until the next click (`unfocusAllComponents`); now the editor
keeps the keyboard. Merged into `main` (2026-12-26),
with a full build of `main` after it.
The owner tried it on Linux (2026-12-26): Esc, Clear movement, the presets, sessions, all fine. Branch **`help-review`**
(from `main`): the help read against the code and corrected (wrong place of `reset to default`, what `new session`
resets, "(mixed)", where a removed preset comes from; SESSIONS, SETTINGS and TOP BAR in sections of their own), and the
Pitch Range tooltip (bottom and top, not left and right). Merged into `main` (2026-12-26).
Then branch **`esc-rule`** (from `main`; owner, guide §3, `SYNC.md` rows 20 and 21): Esc never stops the sound nor a
movement, one step back per press (DESIGN §5, DECISIONS); Region says "Select a shape" with none selected. Tried by the
owner on Linux, all OK, and merged (2026-12-26).
Same branch (owner: jerky when everything moves): the field was drawn 15 times a second, and every mouse move over it
restarted the timer's wait, so it froze meanwhile. Now 60 Hz while anything moves (`updateFrameRate`, timer restarted only
on a change; the square in the SHAPE card too). Standalone under Xvfb + JACK dummy, one shape moving, screen captured at
60 fps: from 16 to 45 changed frames a second, with the mouse moving from 0 to 45; app CPU from 10 % to 19 % of a core.
Same branch, rows 22 and 24 of `SYNC.md`: Panel and Full Screen are icons; the shape menu has copy all to, stop / play and
stop all movements; right-drag with Shift copies all, with a label next to the pointer; an Esc that closed a menu and
stays held does nothing more. What "all" copies: DECISIONS (owner's OK).
Then branch **`guide-commons`** (from `main`, 2026-12-29): `SYNC.md` rows 27 to 37 without 26 (DECISIONS, DESIGN §3), and the
loops (DECISIONS): a pass was 5 ms shorter than its sound, now it is exact. Tried by the owner on Linux (build 52494229074), all
OK, and merged (2026-12-29).
Then branch **`white-slots`** (from `main`, 2026-12-29): the sequence's squares solid white, and Detune and Speed in the SHAPE card (DECISIONS).
Pushed (ed2e05f), Linux build 52533027159. On top of it, branch **`first-sounds`**: the original's eight sounds the first time
(row 26; DECISIONS). With it every row of `SYNC.md` is done.
Detune there is drawn again at every start and every pass (as Lauki and Clinamen).
Merged into `main` on the owner's word (2026-12-29, Linux build 52550905420), `white-slots` with it.
Fixed with it: Rotation with several shapes gave the new value only to the first ones (the slider was read again after a refresh).
Then branch **`guide-38`** (from `main`, 2026-12-29; `SYNC.md` row 38): `Limiter.h` lets nothing over 0 dBFS, also with a broken file, and
`enableMenu` for the scale menu, which took the shortcuts with it when the grid changed while it had the keyboard (test with key
events: it fails without the fix). The tests keep their processors on the heap, or Windows' 1 MB of stack may not be enough.
Merged into `main` on the owner's word (2026-12-29, Linux build 52562699149).
Then branch **`clear-sound`** (from `main`, 2026-12-29; owner): `clear sound` in the shape menu and in the SHAPE card (DECISIONS).
Same branch: slots and shapes go round independently (DECISIONS, DESIGN §3); a locked shape took its slot away. Always one
slot on and one shape unprotected at least; Lock is called Protect in the UI. SAMPLING without Start at.
Not yet tried by the owner.
1. No release yet (`v0.1.0`): the owner tries only Linux; macOS and Windows have only the CI's tests and pluginval.
2. The Release notes must say: a DAW automation of `Scale` recorded before may change scale.

Not covered yet: a host test for LV2 beat counting with a tempo change (guide §6); an example session with
   the demo sounds.

## Reading the original again

The original package is not in the repo (ask the owner for `shell_win.zip`). Movies `app`, `ge_m`, `pr_m` are
Director 8.5 (`XFIR` / `MV93`) without script text: decompile with ProjectorRays
(`projectorrays decompile <file>.dir --dump-scripts`; build needs Boost, mpg123, zlib). The Pd patches are in
`shell/`; the sound engine is `shell_main.pd` → `qsample.pd` (one per buffer) → `here_all_the_effects.pd`
(`xxxflanger.pd`, `tremolo.pd`).

- 2026-12-30: `clear-sound` merged (PR 8, ee38c30). Branch `metronome` (from main): a dot that lights up on each beat and the countdown
  over the slot that records (DECISIONS).
  Same branch: the oscilloscope in the line under each shape, Isolate (Solo at first), and the square as a window over the field (DECISIONS). Later, the selector beat / bar (DECISIONS).
  Then, all from the owner's tests: the square's window is see-through and goes with the selection; a recording goes to its shape when it is
  complete (written into memory first), with the green line; the falling bar and the red numbers. A group recorded with M replays together (each
  shape started late, and a path whose memory was reused did not start again: `PathData::id`, `Model::setMovePaths`). The one of the eight
  that stayed still after M + drag was the one clicked next: a click stopped it, and no longer does.
  Checks (owner, 2026-12-30): while ideas are tried, only the quick tests (g++ 13, engine at 48 kHz, plugin tests); everything before a merge.
  For later: `docs/IDEAS.md` (effects from a shape of N vertices).

Branch **`point-labels`** (2027-01-02, from `status-after-25`; owner): in the points' window, what is written by each point (its number, its volume, and its
place while it is dragged) was in the point's colour and got lost on some shape colours. Now it is dark on a light plate, as the labels of the field's axes,
and over all the points, the dragged one on top; "rec" too. The point itself keeps its colour. Test: on ten shape colours, contrast 7.3 at least (4.5 wanted).
Tried here with g++ 13 (plugin tests, pictures looked at); then g++ 11 and ASan/UBSan
(plugin tests; the engine did not change), engine and host tests: clean. Merged into `main` (2027-01-02). The owner does not need to try it.

Branch **`wiresampler`** (2027-01-02): the app is called **WireSampler** (owner; DECISIONS "The name"). Tried by the owner (run 53268252183), merged into `main`. Plugin tests with g++ 13, g++ 11 and ASan/UBSan,
engine at 48 kHz and host tests: clean. Shell's settings taken over in the real standalone too. To tell the guide session (it was closed): the new name, and how the rename was done (DECISIONS).
`docs/screenshot.png`: a new one (the tests' picture, with `withScenes` off for it). To do before v0.1.0: the full build of the three systems, the notes.
The owner has renamed the repository: `enrike/WireSampler` (2027-01-02). Branch `wiresampler-address`: the address in the help and in CLAUDE.md; to go with the next merge.
Branch `release-0.1.0` (2027-01-02, on the owner's word; it has `wiresampler-address` in it): the full build of the three systems, run 53270240126.
That run: Linux clean; Windows and macOS failed in the plugin tests. Windows: its wider letters made the new title touch Play at 820 px: now the version goes last. macOS: the tests held Ctrl, which is the
right button there: they hold Cmd now, as a Mac user does; the hint of the top bar says Cmd on a Mac. Then another full run of the three.
Run 53272971763 (6c98cff): the three systems clean, tests and pluginval. g++ 11 and ASan/UBSan here: clean. Merged into `main` on the owner's word. **Next: the owner makes the Release v0.1.0** (they have its text); its build uploads the packages: check them.
v0.1.0 published by the owner as a pre-release (tag on cf1f1b8, 2027-01-02). Its build (run 53275459317) failed once on macOS: the plugin test of the glide to the note slept 60 ms and the busy machine took longer than the 150 ms of the glide; not the app. Run again: clean, the three packages are in the Release (looked at; the Linux one opens).
Branch `glide-test`: that test tries again until it catches the glide on its way. To go with the next merge.

**Start here (2027-01-02)**: v0.1.0 is out; nothing running. To merge with the next change: `glide-test` (the sturdier test and this file). Waiting for the owner, not to start alone: the recorded movements of the points (all, or only up and down), SCENES (hidden),
the small faults left of `AUDIT.md` (8, 9, 10, 12 to 16, 18 to 21), the Apple signature.
