# Status (handoff between Claude sessions)

Updated at the end of each session. Read it after CLAUDE.md, docs/DECISIONS.md and docs/ORIGINAL.md.

## Where things are (2026-12-17)

- Port of Shell (ixi software, 2003: Macromedia Director 8.5 interface + Pure Data engine) to JUCE following
  https://github.com/enrike/ixi-juce-guide.
- GitHub repo `enrike/Shell`: `main` holds only the initial commit (README + LICENSE), pushed by Claude at the
  owner's request (decision 19).
- Branch `original-analysis` (local only, on `main`): `docs/ORIGINAL.md` (analysis of the original), the owner's
  answers in `docs/DECISIONS.md`, `docs/DESIGN.md` (proposal of the app structure), `CLAUDE.md`, README.
- No app code yet.

## Next

1. The owner answers questions 2 (number of shapes) and 3 (slot unit, place of the sequence) again and reviews
   `docs/DESIGN.md`.
2. Then branch `first-version` from `original-analysis` and build v0.1.0 in the order of DESIGN.md §10.

## Reading the original again

The original package is not in the repo (ask the owner for `shell_win.zip`). Movies `app`, `ge_m`, `pr_m` are
Director 8.5 (`XFIR` / `MV93`) without script text: decompile with ProjectorRays
(`projectorrays decompile <file>.dir --dump-scripts`; build needs Boost, mpg123, zlib). The Pd patches are in
`shell/`; the sound engine is `shell_main.pd` → `qsample.pd` (one per buffer) → `here_all_the_effects.pd`
(`xxxflanger.pd`, `tremolo.pd`).
