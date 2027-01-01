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

## Sessions in one file (owner, 2027-01-01: yes, minding the size of the files; to be settled in the guide first)

One compressed file with the JSON and the sounds, instead of a JSON with WAVs next to it; and whether FLAC is worth it instead of WAV.

- Today the recordings are written next to the session and the imported sounds are only named by their path: a session that is moved, or whose sounds are, loses them. One file solves both.
- JUCE has what it takes (`ZipFile`, `FlacAudioFormat`). A zip alone saves little on sound. FLAC saves more without losing anything, but it has no floating point: the recordings would become 24 bits.
- To settle: whether the imported sounds always go in, and that the folders of today's sessions still open. Sessions are common to the ixi apps: for the guide, before any code.

## Scenes: what may follow

**Hidden since 2027-01-01** (owner: to think well about it later, and whether it gives something to the other apps too). To show the card again: `InspectorContent::withScenes`, and its part of the help (in git, before that day).

The scenes are done (DECISIONS). Perhaps: keys, MIDI notes or the host to call them; going from one to the next by themselves every so many bars. The guide's session has been told how they
are, to evaluate for the owner in which other apps they are worth having (2027-01-01).

## Another name: Constellations? (owner, 2027-01-01, to think about)

The points that light up look like stars, and the shapes like constellations. If it changes, before v0.1.0: the name is in the plugin's identifiers, the sessions, the folders in Music and the repository. First, whether
another music program has it already.
