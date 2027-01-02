# Decisions

Decisions taken with the owner while building Shell. Shared ones go to
[ixi-juce-guide](https://github.com/enrike/ixi-juce-guide). Numbers refer to the questions in `docs/ORIGINAL.md` §7.

## Analysis of the original (2026-12-17)

- **Port scope** (owner): the objects of the 2D space (shapes, their quads, the sequence slots), how they move and
  what the user does with them, and the sound process are ported; the Director GUI is not. The UI follows
  ixi-juce-guide (top bar, side panel in cards, toasts, sessions…).
- **Reading the original**: the Director movies (`app`, `ge_m`, `pr_m`) keep no Lingo source text, so they were
  decompiled with ProjectorRays; the Pd patches were read as text (a small script lists objects and connections,
  inlets ordered by x as Pd does). The original files are not in the repository.

## Owner's answers (2026-12-17)

- **(1) Material**: nothing else; the Windows package alpha 0.1 is all there is.
- **(2) Number of shapes**: **8 fixed** shapes, buffers and slots for now; making the number configurable is an
  idea for later.
- **(3) Sequence bar**: **identical to the original**, on the field (a strip at the top: `sample →`, `120 bpm`,
  eight squares dragged vertically), not a panel card, **centred horizontally** at the top of the field; slot
  lengths in **beats** (1–12), as the original.
- **(4) Tempo**: own BPM, and as a plugin follow the host's tempo and transport.
- **(5) Sampling**: as proposed — R (and the SAMPLING card) starts and stops it (see 11), round the eight buffers, locked buffers skipped,
  slot n always records into buffer n (fixes §6.6; **undone 2026-12-29**, see the end), input source as the guide's SAMPLING card; recordings live in
  memory and are written as WAV files when a session is saved (a deliberate difference from the guide's SAMPLING
  card, which writes one file per recording). **Buffers are stereo.**
- **(6) Pitch**: as the guide: semitones, linear across the field (x), between Pitch Range min / max (default
  ±12 st), with the Grid (Off / Cents / Scale / Harmonic). Tape-style (pitch and speed together), as the guide's
  apps and the original.
- **(7) Volume from y**: left to Claude: bottom = silent, top = 0 dB, a cubic curve (`gain = t³`, close to the
  original: −18 dB at half height, −60 dB at 10 %), smoothed.
- **(8) Effects**: as the original: the same seven mappings and ranges (1H tremolo rate 0–20 Hz, 1V tremolo depth,
  2H flanger delay 0–30 ms, 2V feedback 0–100 %, 3H LFO depth 0–30 ms, 3V LFO rate 0–30 Hz, 4H flanger level);
  4V stays unused; the global Effects on / off stays; no new effects. Depth and level become linear (0…1 over the
  vertex's travel) as part of fixing the bugs (§6.11, answer 16).
- **(9) Output**: stereo (stereo buffers, stereo output).
- **(10) Look**: the original's polygons with the "tail" and its eight colours, drawn larger.
- **(11) Keys**: Claude changes what is needed to follow the guide (see `docs/DESIGN.md` §5: Space = Play / Stop, R = sampling, M + drag records a movement).
  2026-12-21, owner: **M + drag** (hold M) instead of Alt + drag, because on Linux the window managers take Alt +
  drag to move the window. Alt does nothing in Shell now; the editor keeps M from the host (M mutes a track in many
  DAWs).
- **(12)** Constrain a drag with **Shift**; copy a sound with the **context menu**.
- **(13) Context menus**: kept; the vertex menu's **Start** resumes a stopped path.
- **(14)** Buffers loop all the time, also while they are recorded.
- **(15) Presets**: dropped; the guide's sessions instead.
- **(16) Bugs** of the original (`ORIGINAL.md` §6): all fixed.
- **(17) Plugin type**: left to Claude: an **audio effect** (it processes its input), see `docs/DESIGN.md` §1.
- **(18) Demo sounds**: the eight `newset0_*.wav` of the original go into the repository (tests, screenshots,
  example session).
- **(19) Repository**: Claude creates `main` (initial commit: README + LICENSE). The owner renamed the repository
  to `enrike/Shell`.

## Building v0.1.0 (2026-12-17)

- **Guide checklist (§12)**: what applies and how is in `docs/DESIGN.md` §8. In short: everything applies except
  the sample library row (each shape has its own buffer); the SAMPLING card is adapted (it is the app's core:
  round the eight buffers on the beat, recordings in memory, no time limit); MIDI is declared and unused.
- **Session keys** (guide): the field colour is `backgroundColor`; the SAMPLING card's Source and Gain are plugin
  state (`recSource`, `recGainDb_<source>` on the model's ValueTree), not session data.
- **SHAPE card, compact**: the five shape buttons (Mute, Reverse, Lock, Reset, Random) in one row and the quad
  editor at 186 px, so the whole panel fits at the default 1280 × 960 without a scroll bar.
- **Vertex menu Start** (decision 13): Stop keeps the vertex's path, Start replays it; Reset (vertex or shape)
  forgets it. Kept in memory only (sessions store the paths that are playing).
- **Effects tail**: the flanger's feedback (up to 0.9 on a 60 ms delay) rings for seconds after Stop, as in the
  original; `getTailLengthSeconds` = 4 s (about −60 dB).
- **LV2 beats**: JUCE's LV2 wrapper gives no beat position; the processor counts beats from the song position in
  samples as the guide says (§6: add them up block by block while the song plays on, samples × tempo after a
  start, seek or loop).

## Owner's review of the first build (2026-12-18)

- **Pitch on the vertical**, guides as in Lauki and the other apps (replaces decision 7 and the horizontal pitch
  axis of the first build). **x = pan** (owner's choice): a balance that keeps the stereo image.
- **Volume = the shape's size** (owner's choice "size + slider"): mouse wheel over a shape (over a selected one, every
  selected shape; Shift finer) and a Volume slider in the SHAPE card; saved in sessions (`volume`, 0–1).
- **Playhead** under each shape: a grey line, red up to the play position in its region.
- **Sequence bar text**: the panel's fonts at fixed small sizes (labels sans 12 px, slot values mono 10 px), no
  longer scaled with the window.
- **Guides on by default** (as Lauki: Hide Guides).
- **SHAPE card**: the quad editor at 166 px to make room for Volume (the panel still fits at 1280 × 960).

## Second round of the owner's review (2026-12-18)

- **Effect modes per shape** (owner): Flanger + Tremolo (as before), Filter + Delay, Granular / Stutter; the quad's
  eight values mean something else in each (`kEffectParamNames`). An untouched square is dry in every mode.
- **Fill colour = tone and drive** (owner): HSL lightness → tone (dark = low-pass, light = high-pass), saturation →
  drive, both scaled by the alpha; hue does nothing; no fill by default.
- **Rotation = the effect's speed** (owner): −180…180°, ×0.25…×4 on the LFO and grain rates; Ctrl / Cmd + mouse
  wheel and a Rotation slider.
- **Hide Sequence (S)** (owner): a key and a button next to Clear all buffers; the bar is neither drawn nor
  clickable while hidden, sampling goes on; saved in sessions with the look (`sequenceVisible`).
- Details left to Claude:
  - The Effect, Fill and Rotation controls edit every selected shape when the shown one is selected (as Volume);
    the shape menu also has an **effect** submenu.
  - The fill picker opens on the shape's colour at 50 % alpha when the shape has no fill, so the first click
    already shows a fill; **No fill** in the picker or right-click on the swatch removes it.
  - Ctrl / Cmd + wheel turns 90° per wheel unit (Shift: 18°), the same share of the range as the volume wheel.
    Rotation is clamped, not wrapped (−180° and +180° look the same but sound ×0.25 and ×4).
  - Reset / double-click (the square) leaves the effect, fill and rotation as they are; new session resets them.
  - The quad editor stays upright (dragging a vertex in a turned square would be confusing); the field, the
    selection frame and the hit area follow the turned shape.
  - Session keys: `effect` (id), `fill` (`#aarrggbb`), `rotation` (degrees, 0.1 precision).
  - To keep the panel at 1280 × 960 without scrolling: the quad editor at 132 px and Import sound next to the
    buffer's length and name.

## Slicer's code review, checked against Shell (2026-12-21)

The Slicer session passed on the fixes of Slicer v0.4.1 (enrike/Slicer#29, guide enrike/ixi-juce-guide#23 and
#24); the owner OK'd applying what applies:

- Applied: host bypass = silence; output channels from the output bus (mono output = the downmix on channel 0,
  metered as heard); Rec WAV with no frames deletes its file and says "Nothing was recorded."; sound loading
  catches `std::bad_alloc`, reads in 1M-frame chunks and stops when the model goes away; `StyledButton` repaints
  only on a real change (the guide's UiKit), and the field, the quad editor and the SHAPE card's thumbnails no
  longer repaint while idle; the master gain stops gliding once settled; robustness tests; ASan + UBSan
  (`scripts/asan-build.sh`) and TSan runs; the macOS Sequoia text for the Release notes (`docs/macos-signing.md`).
- Kept as it was: files longer than `MAX_IMPORT_S` (120 s) are **cut**, not refused (Slicer refuses over 30
  minutes): a cut already bounds what a damaged header can make Shell decode, and a long file is still useful.
  JUCE 9 already refuses a WAV chunk longer than the file; a damaged FLAC header claiming hours is the test case.
- Not applicable: host gestures left open by a cancelled drag (each of Shell's parameter edits opens and closes
  its gesture at once); the SAMPLING recorder of Lauki / Slicer (Shell samples in the engine, and `processBlock`
  is silent before `prepareToPlay`); `FloatVectorOperations` for the master gain (the gain is applied inside the
  engine's mixing loop, which is JUCE-free).

## Owner's notes (2026-12-21)

- **M + drag** records a movement (shape or vertex) instead of Alt + drag: Linux window managers take Alt + drag.
- **Several selected shapes edit together**, as in Lauki: when the shown (or right-clicked) shape is selected,
  the SHAPE card and the shape menu change every selected shape (see `docs/DESIGN.md`, Model). In the quad editor a
  drag moves the same vertex by the same amount in each (as the group drag on the field), not to the same place.
- Bug fixed on the way: buffers are told apart by `BufferData::id` + version, not by pointer (a freed buffer's
  address can be reused by a new one with the same version).
- **The fill's hue = the stereo phase** of the shape's effect (owner chose it over "hue = a note tuning the
  resonance"): the hue is a circle, so it maps to a phase. Red = both channels together, cyan = opposite; the
  right channel's flanger, tremolo and filter LFOs are offset, and in Granular / Stutter the grains spread across
  the stereo. Saturation × opacity is the amount (grey / no fill = nothing), so saturation also sets the drive.
- **Guide rules for items with sounds** (2026-12-22, owner's OK to SpinDrum's note; ixi-juce-guide §3): the shape
  menu at mouse up, right-button drag to copy a sound (buffer, region, reverse), audio files dropped on a shape.
  Not applicable here: `sound ▸` (no library) and clone / delete (eight fixed shapes). Copying a sound now also
  copies the region and reverse (the guide's "sound"), from the menu too.
- **Numbered pitch references** (2026-12-22, owner: "igual que SpinDrum"): SpinDrum's rule and function, so every
  app numbers its pitch axis the same way; fewer numbers than Shell had at ±12, but never none in a narrow range.
- **SAMPLING Gain** (2026-12-24, owner's OK to Circles' proposal, guide §6 branch `sampling-gain`): sampling
  Shell's output and playing it back lost 11.8 dB a round (a shape at volume 0.8 = -5.8 dB, the mix × 0.5 =
  -6.0 dB), so repeated resampling faded out. A Gain row under Source, -24..+24 dB in 0.1 steps, one value per
  source, plugin state; applied (glided) before the meter and Start at, so they show what is recorded. Defaults:
  0 dB on the inputs, +11.8 dB on Shell output and Input + Shell output. Four rounds in a row: -0.15 dB (engine
  test). The hint line "Slot lengths and BPM…" moved into the Sample button's tooltip so the panel still fits at
  1280 × 960.
- **Full screen** (2026-12-24, owner's OK to the guide's rule, ixi-juce-guide §3 / §12, #35): V, F11 or the top
  bar's Full Screen (84 px, after Hide Panel, hidden when the bar has no room; at 1280 it fits). The standalone's
  window uses the guide's `FullScreen.h` / `.cpp` (from Slicer, #38): on Linux `_NET_WM_STATE_FULLSCREEN` is asked
  of the window manager before JUCE's kiosk mode resizes it (kiosk alone left the desktop's panel on top); the
  window leaves full screen before it is destroyed (else JUCE saves 0,0); `MaximiseButton` stores no bounds in full
  screen and gives the keyboard focus back after maximising. A held V does not toggle again. Esc order: Help, sound
  drag, full screen, then stop the movements. Neither V nor F11 was used in Shell. Checked with the guide's
  `scripts/full-screen-check.sh` under openbox and KWin (a fake 44 px panel): full = 1920 × 1080 with no panel,
  back = the bounds before, and closing in full screen saves the normal position.
- **What the item cards act on** (2026-12-24, owner's OK, guide §3 #36 / #37): the SHAPE card acts on the
  selected shapes, or on all eight when none is selected; only the badge turns solid amber (ALL SHAPES). Before,
  the card acted on the last shape shown (alone when it was not selected). Owner: with none selected the square is
  disabled (not the last shape shown). Volume of several is relative, mixed toggles are unlit, a mixed Effect
  shows nothing, Import with none selected goes into all eight. `Badge::Tone::all` and `StyledButton::getStyle`
  are added to Shell's copy of `IxiUiKit.h` (not in the guide's template yet).
- **Cards that fold** (2026-12-24, owner's OK, guide §3 / §5 b651433): SETTINGS & SESSIONS split into SESSIONS
  and SETTINGS, both folding (SESSIONS closed, SETTINGS open at first; plugin state). **SAMPLING never folds**:
  sampling is Shell's centre (the guide allows it). `reset to default` moved to the last row of SETTINGS (the guide's
  `SessionRow.h` no longer has it; Shell's copy is the template, unchanged, since the presets). To keep the panel within
  1280 × 960 the quad editor is 124 px (was 132) and no separator goes before `reset to default`.
- **Presets** (2026-12-24, owner's OK, guide §5 "Presets", main 3ed4656): `presets/1 Calm.json`, `2 Rhythm`,
  `3 Melody`, `4 Extreme` in the binary (`SessionStore::addPreset`). Shell has no `samples`: a preset is told by its
  shapes having no `buffer` key (Shell's own sessions always write it, `null` when empty), so every shape keeps its
  sound, and without `image` the background image stays. The files come from `scripts/make-presets.py` (Shell's
  session format, same keys and order); a plugin test checks that Shell writes each back unchanged. Calm: three
  voices, 66 BPM, minor pentatonic, long slots. Rhythm: eight voices, 120 BPM, short slots cut into pulses,
  beat-repeat and tempo delays. Melody: major pentatonic, three shapes moving through it. Extreme (redone 2026-12-25,
  owner: the first was "a lot of noise" and few things moved; it looks better when movement is seen): ±36 st on the
  harmonic series, 140 BPM, the eight shapes fly in closed curves (5 to 17 s) and all their vertices move; extreme by
  movement, with short feedback, few grains and hardly any drive.
- **Background image** (2026-12-24, owner's OK, guide §3 d110f38): Image / Amount / Fit in SETTINGS, PNG / JPG
  dropped on the window. Sessions and the plugin state **link** it (path, name, Amount, Fit), as they do with sounds
  (owner, guide dca044f; at first they carried a reduced copy: those sessions still open). **SETTINGS starts closed in
  Shell** (the guide opens it at first): with the image rows the panel would not fit at 1280 × 960 (owner's choice
  among closing it, a scroll bar or a smaller SHAPE card). The code is the guide's
  `look/BackImage.h`; Shell's part is in `Model` (`readImage`, `imageToJson`) and `FieldComponent` (`backScaled`).
- **Scales** (2026-12-25, guide dca044f): the 16 of the guide's `PitchGrid.h`, Pelog between semitones. `Scale` is a
  host parameter: automation of it recorded in a DAW with an earlier build may pick another scale (say it in the
  Release notes).
- **The colour of the item** (2026-12-24, owner's OK, guide §3 4aad1b2): before SHAPE, the colour of the selected
  shape (14 × 14, corners 3), or of two or three (9 wide, 2 apart); none for more or ALL SHAPES. A faint darker
  edge so that the near-white shape 5 shows on the white card. The badge is not coloured.
- **Mute and Lock on one line** (guide §3, #34, reviewed 2026-12-24): the rule is for apps whose item card has two
  Mute / Lock switches. Shell's are toggle buttons in the SHAPE card's one row (Mute, Reverse, Lock, Reset,
  Random), already on one line, with no state pill; nothing to change.
- **Clear movement** (2026-12-25, owner: "a button to clear the movement"): in the SHAPE card, right of the square's
  values (no extra height). Clears the paths of the shapes the card acts on (selected, or all), on the field and of the
  vertices, and leaves them where they are; before, only the shape menu and Esc did it.
- **Esc never stops anything** (2026-12-26, owner, guide §3 "`Esc` never stops the sound"): pressed by mistake it must not
  change a concert. Before, it stopped every movement. All at once is now Clear movement with none selected, or "stop
  all movements" in the shape menu: no new button needed. With it, Region says "Select a shape" when none is selected.
- **Movements at 60 frames a second** (2026-12-26, owner: "jerky when everything moves"): the guide (§3 Redraw) says 15 fps
  for animation and 60 only while dragging. Here the shapes move by themselves as in a drag, so the field and the square
  go at 60 while something moves (a frame costs about 0.5 ms). To tell the guide session.
- **Copy all** (2026-12-26, guide §3, `SYNC.md` row 24): the sound, region and reverse, volume, effect, fill, rotation, the
  four vertices and their movements; not the place on the field nor its movement (the shapes would lie on top of each
  other), colour, mute, lock or selection. The owner tried it on Linux and said OK.
- **Icons in the top bar, words of the menus** (2026-12-26, guide §3, rows 22 and 24): as the guide.
- **The field's menus in the guide's white** (2026-12-26): the shape and vertex menus had JUCE's dark colours, as a menu does
  not take the editor's LookAndFeel by itself. The header colour comes from the template (guide 9ef1b94).
- **The guide's common changes** (2026-12-29, owner: "apply the common ones"; `SYNC.md` rows 27 to 37): limiter, the wheel
  over a slider changes nothing, Pitch Range moved whole, `R` held counts once, the system's sound card, a recording ends when
  the sample rate changes, the pending plugin state. Row 29's `compare_exchange` is not needed: only the audio thread changes
  the sampler's state. The sampler works 3 ms late with everything, so that the limiter does not shift what is recorded.
- **SHELL is a live sampler** (2026-12-29, owner): no list of imported sounds and no `sound` menu. Its centre is the round of
  sampling over eight buffers; shapes with sounds of their own is what Lauki does. Import stays as a way to fill a buffer: the
  next round records over it, and Lock keeps it. What sounds the
  first time: below.
- **Loops keep their length** (2026-12-29, owner: "fix the loops"): the 5 ms crossfade took its time from the pass, so a loop of
  whole beats ran ahead of the beat by 5 ms a pass. Now it comes after the loop point. Sessions made before sound a little
  different: their loops no longer drift from each other. What is left: a slot is a whole number of samples, so at a tempo whose
  beat is not one, a pass is up to half a sample off (about 1 ms in 100 passes at most).
- **The sequence's squares are solid white** (2026-12-29, owner), an off one too: nothing shows through.
- **Speed of the movements** (2026-12-29, owner: a slider in each object; first 0 to 10, then "0 to 2"): in the SHAPE card, for the
  field and the vertices together, ×1 in the middle. Copy all copies it (it copies the vertices' movements); Clear movement and
  Random leave it.
- **Detune** (2026-12-29, owner): random, per shape, up to ±100 cents, **another at every start and every repetition**, as Lauki
  and Clinamen. For a while on the branch it was the same in every loop until the slider was moved: the owner thought that Lauki's
  was like that; seeing that it is not, they want every app the same (guide session, confirmed here the same day). The card shows
  the range (±). Not the guide's pending "global detune". A detuned loop leaves the beat, as tape style ties pitch and length.
- **The first time it is opened: the original's eight sounds** (2026-12-29, owner, guide §4, `SYNC.md` row 26): `newset0_0..7`, FLAC in the
  binary, 1.9 MB (more than the guide's 1 MB: eight buffers). Turned down 6 dB, as they peak at 0 dBFS: the first Play peaks at about
  -7 to -10 dBFS with the limiter off. Sessions and the plugin state name them (`builtin:newset0_3`), without writing WAV files. A state
  that exists wins, so they never appear for somebody who already used Shell, and cleared ones stay cleared. The owner confirmed
  that they may be distributed (2026-12-29).
- **Clear sound** (2026-12-29, owner: for each shape, in its menu and in the card): empties the buffer; region, effect, place and
  movements stay. On the selected shapes, as everything in the card and the menu; only over all eight the card asks "Sure?" (guide
  §3). A locked shape is cleared too: Lock keeps it from sampling, as with Clear all buffers.
- **Slots and shapes are independent** (2026-12-29, owner: "there can be 8 sequences and one active object, or two sequences and 8
  active objects"): as in the original, one round over the slots that are on and another over the shapes that are not locked. The
  port had tied slot n to buffer n, taking the original's drift for a bug, so a locked shape also took its slot away. What was a
  bug there, a buffer with the length of another slot, stays fixed: the slot that records gives the length. A slot that has just
  recorded is green for 0.4 s, not until the next one finishes. Always **one slot on and one shape unprotected** at least (owner):
  the last one cannot be changed, and a toast says so. The recording goes straight into the shape, as before (the owner: into memory
  first and then to the shape, or straight in, both are fine).
- **Protect** instead of Lock (2026-12-29, owner: "maybe better protect?"): it says what it does, keep the sound from sampling, and in the
  other apps Lock fixes the pan or the pitch. A small umbrella marks it, not a padlock nor the shield tried first (owner). Only the UI changes: sessions keep the key `lock`, the code too.
- **No Start at** (2026-12-29, owner: "it makes no sense in this app"): sampling always starts on the beat and goes on round the slots, so
  a threshold for the first one adds nothing. An exception to the guide's SAMPLING card. An older state's `startAtDb` is ignored.
- **Metronome, visual** (2026-12-30, owner's idea): a dot after `120 bpm` lights up on each beat while Shell plays, so one comes in on
  time, and the slot that records counts its beats down. No click: with a microphone and loudspeakers it would get into every
  recording. The green line from the slot to the shape stays as it is (a curve and drops were offered; the owner prefers the line).
- **The line under a shape is an oscilloscope too** (2026-12-30, owner: "it is hard to tell which sound is in each shape"): timeline and
  waveform in one line. Tried in videos and not wanted: rings that come out of the shape (as Clinamen's), an outline that vibrates, the
  buffer's waveform under it; a second line above would be eight lines more. Standalone playing, nothing moving: from
  9 % to 12 % of a core (30 frames a second instead of 15).
- **Solo** (2026-12-30, owner: "as Clinamen"): the same as there. A switch in the SHAPE card: only the selected shapes are heard and it follows
  the selection; none selected, all of them. Mute wins; the others go on moving and recording; drawn faint. Not saved; a session, a preset,
  `new session` and `reset to default` turn it off. Sampling Shell's output records what is heard. The card's six buttons go in two rows.
- **The square is a window over the field** (2026-12-30, owner: "as in the original Shell"): larger, and the panel gets shorter. Everything else
  stays in the SHAPE card. Its background is see-through (owner), so the shapes under it are
  seen; to click on one, hide the window (Q).
- **A recording goes to its shape when it is complete** (2026-12-30, owner: "the green line has to come out when the sample has just been
  recorded and is launched to the object"): it was written into the shape while it recorded, and the line came out at the start. This
  replaces decision 14 (in place). So a protection changed while a slot records counts at its end, and Stop drops an incomplete recording.
- **A bar falls from a slot's number to its square while it records** (2026-12-30, owner), in place of the one that crossed the square from
  left to right; when it gets there the green line comes out. The numbers are all red while sampling.
- **The square's window goes with the selection** (2026-12-30, owner): a click on the background puts it away.
- **The slots count beats or bars** (2026-12-30, owner): he set 30 bpm and slots of 5 to 8 to get recordings of 10 to 16 s. With bars that is
  5 to 8 at 120 bpm: the tempo stays the music's, and it works with a host's tempo. The defaults do not change.
- **One colour per vertex** (2026-12-30, owner), in the square's window and in its values in the SHAPE card; one that replays a movement has a
  red ring. Effects and Pitch share a row in SETTINGS; Limiter keeps its own, for the amber label.
- **Solo stays when the selection is cleared** (2026-12-30, owner): a click on the background let all the shapes be heard again, which was odd.
  The last ones selected go on alone (`Model::soloed`). Clinamen still lets all be heard; told to the guide session.
- **Solo is called Isolate** (2026-12-30, owner, in the guide): it is not the Solo of a mixer but one switch that follows the selection. In the code, `solo`.
- **A click does not stop a movement** (2026-12-30, owner): a shape or a vertex that moves lost its movement with a click; now only a drag stops it.
- **No aliasing when the pitch goes up** (2026-12-30, owner): `ixi/source/CleanReader.h`, a file on its own so that the other apps can copy it if the owner
  likes it. What does not fit goes from audible to about -68 dB at +12 st; what fits keeps its level; at the original pitch and below nothing
  changes. CPU of the engine with the eight shapes at +12 st: 1.8 % to 5.2 % of a core; at +36 st, 15 %. The drive (below) and the grains of
  Granular / Stutter are apart.
- **The drive without aliasing, and nothing under 20 Hz** (2026-12-30, from a recording of the owner's that went from 0 to +36 and -36 st): the drive's
  harmonics folded back 18 dB under a high tone; it now runs at four times the rate (`dsp/Oversampler.h`, a file on its own too) and they are gone.
  At -36 st a hum went down to 6 Hz, not heard, and took nearly all the level at the limiter: a second order high-pass before it. The eight
  shapes with full drive: from 3.2 % to 7.5 % of a core. The grains of Granular / Stutter still have aliasing.
- **No knock where a loop ends** (2026-12-30, owner: "a plock when I get near +36, a little before as I go up", with two recordings): at the end of the
  sound the pass that ends was read back as in a mirror, which folds a low tone; a longer crossfade does not help. Now the sound goes on with its own last
  period (`ixi/source/LoopEnds.h`, a file on its own too). The crossfade is
  still 5 ms and a pass its exact length. It was only half of it: the owner still heard it (another recording).
- **And the end of the loop in step with its beginning** (2026-12-30, the same knock): a tone that does not fit the loop a whole number of times was cut in the
  middle of a wave, and the two passes nearly cancelled each other in the crossfade. A pass now reads a little more or less of the sound, up to 15 ms and 1.5 % of
  the loop (26 cents; about 2 cents in a loop of 10 s), that much faster or slower, so it lasts the same (`LoopEnds::stretch`). Nothing changes when the two
  ends are not alike (a rhythm). The owner's sound at +36 st, cut at half a wave: from a dip of 4.1 dB to 0.4.
- **Smooth loops, a switch** (2026-12-30, owner: "can it be optional? I like both"): in SETTINGS, for all the shapes, as Lauki's Loop crossfade; on at first, in sessions,
  a host parameter. Off, a tone is cut where the loop ends. Only the fit is optional: the sound is never read back as in a mirror.
- **Copies, tried** (2026-12-31, branch `copies`; Claude's proposal from the owner's idea that the effect should come from the shape, with their go-ahead for a test): a
  fourth effect mode, with the other three as they were, to compare by ear and then decide which go. Each vertex is a copy of the loop, louder the farther from its corner
  (in it: none, so an untouched square is dry); across = how late, 0 to 2 beats in quarters; up / down = its pitch, an octave each way in semitones, or on the Scale grid's notes.
  A copy starts again with each pass of the loop, so it never runs away from it. One rule for any number of vertices. It covers two of the ideas of `docs/IDEAS.md`: an echo is
  a copy that comes later. The fill's hue spreads the copies; the rotation did nothing yet.
  First heard by the owner on 2026-12-31: they like it a good deal. They asked whether it minds the region: it does, and now a test says so. That test found a click of the loop itself
  (older than the copies) while the region is dragged: a second jump cut the crossfade of the first.
- **Only Copies** (2026-12-31, owner, after hearing it): the three effect modes are out (engine, Effect menu, shape menu, session key `effect`,
  that older sessions may have: it is not read, and their squares sound as copies). This replaces decision 8 and "Effect modes per shape". The strange sounds heard in the old effects go with
  them. Claude's, for the owner to hear: the **rotation**, which was the effects' speed, turns the places of the copies (pitch and lateness, not level, so an untouched square stays dry);
  the four presets were made again with copies; the fill's hue spreads them.
- **A shape does not go out of the field more than a quarter** (2026-12-31, owner, who had one half out at the bottom and did not see where a low sound came from): the centres move
  inside a margin, with the whole range of pan and pitch in it; the ruler and the guides go with them. The line of a shape with no room under it is drawn over it.
- **Edit Paths** (2026-12-30, owner's idea: "draw the path that each one goes along, with some points to drag"): `E` or a button in the SHAPE card; only the selected
  shapes, or eight paths would fill the field. A recording's hundreds of points show as 20 handles at most (`PathEdit.h`); one takes the line along up to the
  ones next to it: where it goes changes, not when. The shape goes on from where it was. Not saved. The owner tried
  it and it is enough: no adding or deleting points, no drawing a path from nothing, no paths of the vertices.
- **A quick press on what moves is a click** (2026-12-30, owner: one chases it, so "it nearly always ends up as a drag and it stops"): for the first
  0.25 s nothing is dragged, however far the pointer goes; held longer and moved 4 px, it is a drag, and the shape or vertex comes to the pointer.
  What is still is dragged from 2 px on, as before, and M + drag records at once (`ui/ClickOrDrag.h`).
- **Shapes of 0 to 4 points, tried** (2026-12-31, owner's idea, branch `points`, to compare with the square before deciding): the copies only make sense if a shape says how many it has. A
  shape starts with none, the loop alone; each point is pulled out of the starting point (the middle of the left edge), where a copy would be the loop itself: no delay, no pitch change. Drawn as
  the owner asked after seeing it: a line from the starting point to the first one and on through the others, closed between themselves from three on (a figure with a tail, as the original's). Its box is always drawn, faint, so that one without points can be clicked and dragged. Where a point is no longer says how loud it is: all are as loud
  as the loop, and the mouse wheel over one changes it. Sessions from before: the vertices that were pulled in are points in the same place, the ones in their corners none. The presets were made again.
- **No Hide Square button, and a small Fill** (2026-12-31, owner): a click on the background already puts the window away, so the button was one too many (`Q` stays, and says how to bring it
  back); Fill was far too wide for its height: now a small swatch after Speed.
- **No Effects on / off** (2027-01-01, owner: it makes no sense): since the effects are out it only switched off the points and the fills. The parameter is gone too (nothing is released yet); a session
  that had it off now sounds with its points and fills.
- **The points' window can be moved** (2027-01-01, owner), by a strip at its top, as inside it a drag moves the points. By default it is 10 px more to the left.
- **Silence while the app opens** (owner, 2027-01-01: a noise of 1 or 2 ms of the sounds that Shell is born with). The audio starts before the sounds of the last state have been read, so their shapes are empty until
  then; a state written meanwhile names what is coming (`Model::coming`). A session opened while it plays is as before: the old sounds go on until the new ones are there.
- **The lines between the points do not cross** (2027-01-01, the owner agreed): joined as they were pulled out while nothing crosses, else in the shortest order without crossings (`joinOrder`). The drawing
  only: the numbers, the colours and the sound stay.
- **Loops in time** (2027-01-01, proposed here, the owner liked it): Free (at first) / Beat / Bar for each shape, one button beside Forward. In time, a pass begins only on a beat or a bar of 4, sounds once,
  and there is silence until the next (the owner's choice; the other was to go round until the beat, and be cut). A pass that would end less than 1/16 of a beat after the beat is cut there, or a sound of
  one beat would sound every two with a little Detune (`EARLY_BEATS`). No Smooth loops in it: nothing follows the end. Each point sounds once in each pass, as late as it is, also over the next one; in Free
  it goes round with the loop. A new sound waits for its beat; a recording goes on at once from it. Session key `loopStart` ("beat", "bar"), only when it is not Free.
- **The SHAPE card in parts** (2027-01-01, owner: Speed belongs with Edit Paths and Clear movement, in a part called movement; they chose this order from a picture): the shape (Mute, Isolate, Protect; how its loop goes; Volume, Detune, Fill),
  POINT VOICES (what each point is, Chance, Rotation, and Reset and Random, which the owner saw that are of the points only: what does nothing without points; the owner chose the name: as the voices of a canon, the same sound, each coming in at its time and pitch. Not "echoes", which die away, nor "sequencer", which is the bar at the top), MOVEMENT (Edit Paths, Clear movement, Speed) and the sound (Region, Import, Clear). No new controls, and not a card of its own.
- **The points' window in Mirror, Beat and Bar** (2027-01-01, owner, from drawings). Mirror: the sound once, and the playhead goes back over it, in place of twice the beats with a line where it turned; each point sounds as the
  line goes and as it comes back. Beat and Bar: the whole repetition with its silence in grey, where points can be, unlike in Free; there a point is a place in the bar, and stays on its beat whatever the pitch. Changing
  from one to another leaves the points where they are in the window. This replaces "no points after the end of the sound, also in Beat and Bar" below.
  The line where the sound ends only when it ends before the last beat (owner). The owner asked whether the region goes well with all of this: 135 cases in the engine tests (`testVoicesRegion`), which found that with Mirror
  in Beat and Bar, away from the sound's own pitch, points came in at the wrong time in the first repetition (now they go with the loop, as in Free), and clicks as the region was closed to some samples.
- **The starting point shows when the loop begins** (2027-01-01, owner), as the points do, in the window and on the field.
- **Recorded movements of the points** (2027-01-01): the owner asked to look at them, and doubts that they are needed. One that went across against the loop could miss it at every pass and never sound: fixed
  (`Voice::copyMoves`). In Beat and Bar, each repetition takes the points as they are when it begins.
- **A point sounds once in each pass** (2027-01-01, owner, with a recording: more sounds were heard than points, and glitches while points were dragged). A voice higher than the loop began again to fill the pass; now there
  is silence after it, which a sustained sound shows (said to the owner). A voice was also tied to the place of its point and jumped in the sound at every quarter of a beat of a drag; now what sounds is left alone, and only
  its pitch follows. Beat and Bar already did so.
- **The points' window measures the sound, in beats** (2027-01-01, owner: a point in the middle has to be half the sound; then, that the window measures beats and shows where the sound ends): before it was
  always 2 beats. The place of a point is a part of the sound, so half way stays half way with another recording, another tempo, and up or down the field (told to the owner before making it). No points after the
  end of the sound, also in Beat and Bar, where there may be silence there. They go on the quarters of a beat as they are dragged, or to the end. Older sessions sound as they did; the four presets
  are read with the new measure. The playhead in the window is the owner's idea, with the doubt of the CPU: some 0.4 % of a core while it plays, nothing else of the window is painted.
- **The middle line of the points' window** (2027-01-01, owner: not seen on some backgrounds): black or white, as much of it as that colour needs (`QuadEditor::lineInk`), not a grey of its own.
- **Each recording has a file of its own, which is not written over** (2027-01-01, from the audit; the owner accepted its points 1 to 7 and 11): `<session>-buffer<n>-<date>-<time>.wav` beside a session,
  `buffer<n>-<date>-<time>.wav` in the folder of the plugin state. A saved project, another session, a copied shape or a duplicated track may be naming the file, and nobody can know it. Taken here:
  - Shell deletes only what it has written for its own state of every second, when the shape has another recording already and no host has been given that state (`Model::dropFiles`): before, those were written over.
    What a host has been given, and what is beside a session, stays for ever: who cleans it is the owner's to decide.
  - A session that does not fit in the disk is not saved at all: the one that was there stays. The recordings of a project are tried again, every ten seconds and each time the host asks.
  - A sound that is not found leaves its shape empty and its link in what is saved, until the shape gets another sound or `clear sound`. The message waits for the window when there is none.
  - Without an audio input, sampling does not start (Output and Input + Output do); if the input goes, it ends.
  - A preset leaves Protect as it is, as it does with the sounds; a session brings its own.
  - A tempo that changes while a slot records: the slot goes on to its last beat, so that recording has its beats as they were played. If the host jumps, the next one waits for its beat.
- **Save with sounds** (2027-01-01, owner): the guide's `.ixisession` (README §5), as it is in the templates; Shell is the first to have it. The recordings without a file are written first in the folder of the state
  (`Model::sessionWithFiles`), which the session of the list names while it is there.
- **Old recordings go to the trash** (2027-01-01, owner: they cannot just pile up; the plan was told to them and accepted). Only Shell on its own: its recordings are in `state/standalone/<instance>`, and as it opens, those
  that its last state does not name go to the system's trash (`Model::tidyStandalone`); not those of another Shell that is open (a lock for each), and nothing if the state could not be read. A session saved over itself
  sends there the recordings that it named and no longer does, unless another session of the same folder, one in the list or this Shell uses them (`tidySession`). In a host nothing is tidied, nor its sessions: a project that Shell does not know of may be using them.
  What was in `state` from before stays: nobody can tell whose it is. This replaces "who cleans it is the owner's to decide" below.
- **The SCENES card is hidden** (2027-01-01, owner: no time now to think well about it, and about what it could give to the other apps). `InspectorContent::withScenes`; the model, the tests and the scenes in the sessions stay.
- **Scenes** (2027-01-01, the owner's layout: slots to choose, Load and Save, kept in the sessions). Eight numbers and not a menu, so that on stage one sees which are full. A scene is the eight shapes
  without their sounds nor Protect; the sequence and the settings are not in it. The shapes glide there in Time (2 s at first, 0 = at once; up to 5 min on an exponential slider, half way is 10 s: owner), eased. A mute fades; a point comes out of the starting point
  or goes back to it; the rotation takes the short way. Movements: one that is the same in both goes on, the others stop where they are and the scene's start together at the end. What the user
  touches on the way is the user's (`Model::stepScene` compares with the last value that it wrote). In the session: `scenes` (null = empty), `scene`, `sceneSeconds`, only when they say something; a preset without them
  keeps the user's. Not yet: keys, MIDI or the host calling them.
- **Undo for the last recording** (2027-01-01, proposed here, the owner liked it), Ctrl / Cmd + Z and a button beside Overdub: one for each shape, the last recorded first. Only recordings: an import, a
  copy or emptying a shape drops what was kept. The audio thread keeps the sound replaced (`BufferSlots::previous`) instead of using its buffer again, so Undo copies nothing; a render faster than real
  time that runs out of buffers takes the oldest one kept. Undone in the middle of an overdub, its slot begins again at the next beat, as what it had was on top of the sound undone; the same now with
  an import. Every change of a buffer fades now (5 ms); before, only the recordings.
- **Chance** (2027-01-01, proposed here, the owner liked it), a slider of the SHAPE card, 100 % at first. In a session only when it is less. At first it left out whole passes, loop and points;
  the owner, the same day: the loop is the base and always sounds, and chance is for the layers that the points add. So in each pass of a point it sounds or not, each on its own. The level of the loop does
  not change with it. Without points it does nothing.
  In the window, a point flashes each time it begins to sound (owner, to see how it works), with or without chance: the guide's trigger feedback in its colour. Since 2027-01-01 (owner) as on the field, a square on its corner for 110 ms, painted twice; before, a ring that opened.
  While a point is dragged, its pitch and how late it is are beside it (owner, chosen from two pictures; the other was fixed marks on the axes): beats, not milliseconds, so that it holds when the tempo changes.
  On the field, where the shapes are small, a square standing on its corner, 11 pixels high, in the point's colour, that appears for 110 ms (owner: simple and light); painted twice, when it comes and when it goes, and nothing else with it.
  With this row the panel no longer fits at 1280 x 960 with SETTINGS open (closed at first): it scrolls.
- **Not wanted** (owner, 2027-01-01): a region that moves by itself. 
- **Overdub** (2027-01-01, owner: sampling that adds to what the buffer has, building up), a button beside Sample, off at first; a host parameter, and as the rest of SAMPLING not in the sessions.
  Taken here, for the owner to judge: what was there goes down 1.4 dB at every recording over it (`OVERDUB_KEEP`), so that it never ends up too loud; a sound shorter than the slot goes round under it; both begin together.
  The slot says how long the result is, also when it is shorter than what was there, which is then cut (owner; the first build kept the longer of the two whole). No undo: Protect keeps a sound.
  The old sound is added while it records, not at the end, which would be a lot at once for the audio thread; so its shape is chosen when the slot begins.
- **Mirror** (2027-01-01, owner): the loop goes there and back, 0 to 1 and 1 to 0. One button with three states, Forward, Reverse, Mirror (owner: three states; the words chosen with them:
  not "Play", which is the top bar's), instead of Reverse; Mixed when the shapes of the card differ. In the engine the head goes forwards over twice the region and what it reads is folded at the
  ends (`ShellEngine::Fold`): a pass, for the copies' delay and for the detune, is there and back. Nothing for Smooth loops to fit. In a session, `mirror` is written only when on.
- **What stands still goes to its note** (2027-01-01, owner, decided in the guide's session and tried here first): with Scale or Harmonic a still shape is seen at the height of the note that it plays
  (`Model::noteHeight`), in a glide of 150 ms. The height that the user gave stays in `Shape::y`, and the engine and the sessions have that one: no sound changes, trying scales does not carry a shape
  away, and Grid Off or Pitch OFF brings it back. A new height is given by a drag, or by the arrows, which with notes go to the next one; moving a shape only sideways keeps the height given.
  A recorded movement goes on as it was; when it stops or is cleared, the shape goes to its note. Esc in a drag puts back the height given too. **Cents** is as before: only a drag sticks
  to it, the sound stays as placed. A host that automates Grid, Scale or Pitch Range gets nothing back: the glide is only drawing.
- **Ctrl + drag records a movement, and no longer M** (2026-12-31, owner: on a laptop's trackpad M + drag did not move the shape). Linux stops the trackpad while a letter is held, not while Ctrl, Shift,
  Alt or Super is (libinput 1.25, `tp_key_is_modifier` in evdev-mt-touchpad.c). Not kept: M pressed before the drag, as in the first Lauki (one could not tell when it was on). Ctrl + click still adds to
  the selection or takes out: only a drag records, and of a shape that was not selected, that one alone.
- **The rotation moves the points** (2026-12-31, owner): "either it is good for something or we take it out". Turning the points changes where they are, so each sounds as where it gets to, as if
  dragged there by hand; the starting point, the line of reference and the box stay. 0 to 360 degrees, 0 at the left as the other sliders. They turn on a circle round the
  middle (owner; at first on a square, so that none left the area): one that would go out stays at the edge meanwhile. Not kept: the rotation as the place where the loop starts
  (Claude's; the owner doubted that it could be heard), and a window that turned whole, with nothing changing in the sound.
- **The fill's hue is a resonance** (2026-12-31, owner; its strength, right): from pure red to pure green nothing was heard, as the hue only spread the copies and a shape without points has none. Now it
  chooses the frequencies that stand out, low at red to high at violet. The spread stays with it.
- **The rotation only turns the drawing** (2026-12-31, owner): turning the places of the copies too (Claude's), with rings in the square to show them, was hard to understand. One rule: the
  vertices place the copies, and nothing else does.
- **SAMPLING is the first card** (2026-12-31, owner's idea): SAMPLING, SHAPE, SESSIONS, SETTINGS. In Shell one samples first, and at the top its button never moves, as SHAPE is the one
  that folds. An exception to the guide's order (the app's own cards above, the general ones below). Who has moved the cards keeps their order.
- **SAMPLING does not fold, also with the cards that move** (2026-12-30, owner; guide's row 40): it can be dragged to another place, but stays open.

## The name: WireSampler (owner, 2027-01-02)

- **Shell is now WireSampler**, before the first release. "Shell" could not be found on the net. The new name says both halves: figures made of wires, and a live sampler;
  before tape, sound was recorded on a wire. Seen and left: Constellations, Octant, Tangle, Skein, Ravel, Vertex, Traverse, Vernier (in use by other music software), Almagest (too esoteric),
  Quintant, Maskor ("shell" in Basque; too dark), anything with "loop". No music software called WireSampler was found (web and GitHub; trademarks not looked at). The nearest: AudioThing's *Wires*, an effect.
- **Changed**: the name everywhere it is seen, the packages, `BUNDLE_ID net.ixi-audio.wiresampler`, `PLUGIN_CODE Wsam`, the LV2 URI, `Music/WireSampler`, the settings file. A DAW sees another plugin: a project
  with Shell in it needs it put again (no version had been released).
- **Kept**: sessions saved by Shell open (`olderNames`); the standalone takes Shell's settings the first time, with its sessions and sounds; what was recorded stays in `Music/Shell` and is used from there. Nothing there is moved or tidied.
- The original of 2003 is still called Shell (README, help, `ORIGINAL.md`), and so do the entries before this one. In the code, the namespace and the classes keep their names: nobody sees them.
