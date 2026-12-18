# Status (handoff between Claude sessions)

Updated at the end of each session. Read it after CLAUDE.md, docs/DECISIONS.md, docs/ORIGINAL.md and
docs/DESIGN.md.

## Where things are (2026-12-17)

- Port of Shell (ixi software, 2003: Macromedia Director 8.5 interface + Pure Data engine) to JUCE following
  https://github.com/enrike/ixi-juce-guide.
- GitHub repo `enrike/Shell`: `main` holds only the initial commit (README + LICENSE).
- Branch `original-analysis` (local): `docs/ORIGINAL.md`, `docs/DECISIONS.md`, `docs/DESIGN.md`, `CLAUDE.md`.
- Branch `first-version` (local, from `original-analysis`): **v0.1.0 built as in `docs/DESIGN.md`**:
  - `dsp/ShellEngine`: clock (own BPM or the host's), eight stereo buffers handed over without allocating on the
    audio thread, players (Hermite, region, crossfaded loop, reverse, pitch from x, gain from y), tremolo + flanger
    from the quad, the beat-synced sampler round the eight buffers, movement and vertex paths replayed on the
    audio thread.
  - `Model`: shapes, selection, sequence, buffers (import, copy, peaks), sessions (buffers written as WAV next to
    the session), plugin state (memory-only buffers written to `Music/Shell/state/<instance>/`).
  - UI: field (shapes, sequence bar centred at the top, guides, selection, paths with Alt + drag, menus), panel
    (SHAPE with the quad editor and region, SAMPLING, SETTINGS & SESSIONS), top bar, help.
  - Tests: engine (70 checks at 44.1 / 48 / 96 kHz), plugin (processor + editor, keys, mouse, sampler, sessions,
    state, Rec WAV, drop; writes `editor.png` / `editor@2x.png` / `editor_dark.png` when given a folder), host
    (VST3 + LV2 in a JUCE host). All pass; also built with g++-11.

- 2026-12-18, owner's review of the first build (on `first-version`): pitch on the vertical with Lauki's guides,
  x = pan, volume = the shape's size (mouse wheel, Volume slider), a playhead under each shape, smaller sequence
  bar text (DECISIONS, "Owner's review").

- 2026-12-18, second round of the owner's review (on `first-version`, **engine done, UI not yet**). Decisions:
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

## Next

1. **Model + UI for the second round** (nothing done yet):
   - `Shape`: effect, fill colour (with alpha; default transparent = no fill), rotation; push them to the engine
     (tone / drive from `fillSound` with the colour's HSL lightness / saturation and alpha).
   - Sessions / state: keys `effect` (id), `fill` (hex ARGB), `rotation`, and the sequence bar's visibility.
   - Field: draw the fill inside the quad, draw the shape rotated; Ctrl/Cmd + wheel rotates (all selected shapes
     when over a selected one, like the volume wheel).
   - SHAPE card: Effect ComboBox + Fill swatch (ColourSelector with alpha in a CallOutBox, like the background
     picker) on one row; Rotation slider row (double-click -> 0); quad tooltips per mode from
     `kEffectParamNames`. Shape buttons and the quad editor show the fill.
   - SAMPLING card: "Hide Sequence (S)" sharing the "Clear all buffers" row.
   - The panel must still fit at 1280 x 960 without scrolling (now 916 px of room; save space by moving Import
     into the buffer-info row or a smaller quad if needed).
2. Plugin tests for all of that (effect menu, fill, rotation wheel / slider, S key, session + state round
   trip), help text, README / DESIGN / DECISIONS, g++-11, screenshot crops for the owner, local commit; push
   only when the owner says "sube".
3. Guide branch `shell-porting-notes` (ixi-juce-guide) pushed, waiting for "mergea".
4. Not covered yet: a host test for LV2 beat counting with a tempo change (guide §6); an example session with
   the demo sounds.

## Reading the original again

The original package is not in the repo (ask the owner for `shell_win.zip`). Movies `app`, `ge_m`, `pr_m` are
Director 8.5 (`XFIR` / `MV93`) without script text: decompile with ProjectorRays
(`projectorrays decompile <file>.dir --dump-scripts`; build needs Boost, mpg123, zlib). The Pd patches are in
`shell/`; the sound engine is `shell_main.pd` → `qsample.pd` (one per buffer) → `here_all_the_effects.pd`
(`xxxflanger.pd`, `tremolo.pd`).
