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
