# Status (handoff between Claude sessions)

Updated at the end of each session. Read it after CLAUDE.md, docs/DECISIONS.md and docs/ORIGINAL.md.

## Where things are (2026-12-17)

- Port of Shell (ixi software, 2003: Macromedia Director 8.5 interface + Pure Data engine) to JUCE following
  https://github.com/enrike/ixi-juce-guide.
- The GitHub repo `enrike/shell` is empty (no `main` yet).
- Branch `original-analysis` (local only): `docs/ORIGINAL.md` (analysis of the original), `CLAUDE.md` (working
  rules from the guide's template), README (short), LICENSE (GPL-3.0).
- No app code yet.

## Next

1. The owner reviews `docs/ORIGINAL.md` and answers its questions (§7); write the answers in `docs/DECISIONS.md`.
2. Propose how Shell fits the common template: panel cards, host parameters, which parts of the guide apply (§12
   checklist, written in `docs/DECISIONS.md`). Only then start the code.

## Reading the original again

The original package is not in the repo (ask the owner for `shell_win.zip`). Movies `app`, `ge_m`, `pr_m` are
Director 8.5 (`XFIR` / `MV93`) without script text: decompile with ProjectorRays
(`projectorrays decompile <file>.dir --dump-scripts`; build needs Boost, mpg123, zlib). The Pd patches are in
`shell/`; the sound engine is `shell_main.pd` → `qsample.pd` (one per buffer) → `here_all_the_effects.pd`
(`xxxflanger.pd`, `tremolo.pd`).
