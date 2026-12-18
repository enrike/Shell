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

## Next

1. The owner tries the new build ("sube" pushes `first-version`).
2. Open questions put to the owner (2026-12-18): the polygon's colour driving the sound, other effects / choosing
   what each vertex controls, hiding the sequence bar.
3. Not covered yet: a host test for LV2 beat counting with a tempo change (guide §6: a play head that counts
   samples on its own); an example session with the demo sounds.

## Reading the original again

The original package is not in the repo (ask the owner for `shell_win.zip`). Movies `app`, `ge_m`, `pr_m` are
Director 8.5 (`XFIR` / `MV93`) without script text: decompile with ProjectorRays
(`projectorrays decompile <file>.dir --dump-scripts`; build needs Boost, mpg123, zlib). The Pd patches are in
`shell/`; the sound engine is `shell_main.pd` → `qsample.pd` (one per buffer) → `here_all_the_effects.pd`
(`xxxflanger.pd`, `tremolo.pd`).
