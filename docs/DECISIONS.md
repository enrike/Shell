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
- Pending: the owner's answers to `docs/ORIGINAL.md` §7, then the proposal of how Shell fits the common template
  (cards, host parameters, guide §12 checklist), written here before any app code.
