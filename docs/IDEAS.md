# Ideas for later

Nothing here is decided.

## Effects from the shape (owner, 30 Dec 2026)

The owner is not convinced by the effects. To think about: something interesting to do with the shape itself, a modulation or an effect that
makes sense for it. A shape now has 4 vertices; it could have from 2 (or even 1, plus the starting point at the left) to N, each vertex a
control of something. So: what fits any number of vertices, each with its X and Y?

Done with 4 vertices (2026-12-31, DECISIONS "Only Copies"): the first two of these, together. Shapes of 0 to 4 points: tried in the branch `points`. Left: the third.

- **Each vertex a play head** of the same loop: X = where in the loop, Y = its pitch or level. One vertex is the loop as now; more, a chord or a canon.
- **Each vertex an echo**: X = its time, Y = its level (or pitch, or filter). N vertices, N echoes.
- **The outline as a curve**: read from the starting point, vertex by vertex, once per loop; its height moves the volume, the filter or the pitch.
  Two vertices, a ramp; more, a rhythm.

## Sessions in one file (owner, 2027-01-01, to think about)

One compressed file with the JSON and the sounds, instead of a JSON with WAVs next to it; and whether FLAC is worth it instead of WAV.

- Today the recordings are written next to the session and the imported sounds are only named by their path: a session that is moved, or whose sounds are, loses them. One file solves both.
- JUCE has what it takes (`ZipFile`, `FlacAudioFormat`). A zip alone saves little on sound. FLAC saves more without losing anything, but it has no floating point: the recordings would become 24 bits.
- To settle: whether the imported sounds always go in, and that the folders of today's sessions still open. Sessions are common to the ixi apps: for the guide, before any code.

## Scenes, and loops in time (proposed 2027-01-01, the owner likes both)

- **Scenes**: how the shapes are now (place, points, volume) kept in a button, and then in another; pressing one, the shapes glide there in some seconds. To settle: how many, how long the glide
  lasts, and what happens to recorded movements (a shape that moves has no single place).
  The owner's idea of it: a row of buttons, or a menu, with N slots, and Load and Save: choose the scene, then load it or write how things are now over it. Kept in the sessions.
  The owner wants this one next (2027-01-01) and sees it in the other apps too: once it is approved here, propose it for the common guide (the guide's session was archived that day and has not been told).
- **Loops in time**: a switch for each shape so that every pass begins on a beat or a bar. Today the pitch changes the length, so the shapes drift from each other, which is often what is nice: off at
  first. To settle: what fills the time when the pass is shorter than the beat (silence, or it goes round), and that a longer one is cut or waits for the next.
