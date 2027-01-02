#!/usr/bin/env python3
# ixi audio — writes WireSampler's four presets (guide §5 "Presets") to presets/*.json.
# They are WireSampler sessions (the same keys, in the same order, as Model::toSessionJson) without the per-shape
# `buffer` and without `image`, so loading one keeps every shape's sound and the background image.
# The plugin test checks that WireSampler writes each one back unchanged (it is a session of the app).
# Usage: python3 scripts/make-presets.py      (then build: the presets go into the binary)
import json, math, os

E = 199.0                      # EDIT_SIZE: the quad's square
ROOT = os.path.join (os.path.dirname (os.path.abspath (__file__)), "..", "presets")


def r4 (v):
    return round (float (v), 4)


def points (*copies):
    """The points of a shape, copies of the loop: (semitones, how late) or (semitones, how late, volume 0..1); late: 0 to 2, the whole sound; four entries, None = no such point."""
    out = [{"x": round (E * c[1] / 2.0, 2), "y": round (E * (0.5 - c[0] / 24.0), 2), "volume": r4 (c[2] if len (c) > 2 else 0.85)} for c in copies]
    return out + [None] * (4 - len (out))


def y_for (st, lo, hi):
    return r4 ((st - lo) / (hi - lo))


def path (points, duration):
    """A movement path: (t, x, y) points, looped every `duration` seconds."""
    return {"t": [round (float (t), 3) for t, _, _ in points],
            "x": [r4 (x) for _, x, _ in points],
            "y": [r4 (y) for _, _, y in points],
            "duration": round (float (duration), 3)}


def shape (x, y, q=None, volume=0.8, fill="#00000000", rotation=0.0, mute=False, reverse=False,
           region=(0.0, 1.0), move=None, vertex=None):
    return {"x": r4 (x), "y": r4 (y), "points": q or points(), "volume": r4 (volume), "fill": fill,
            "rotation": round (float (rotation), 1), "detune": 0.0, "moveSpeed": 1.0, "mute": mute, "reverse": reverse, "lock": False,
            "regionStart": r4 (region[0]), "regionEnd": r4 (region[1]),
            "path": move, "vertexPaths": vertex or [None, None, None, None]}


def session (settings, shapes, beats, master=0.0):
    s = {"masterVolumeDb": round (float (master), 1), "bpm": float (settings["bpm"]), "syncToHost": True,
         "pitchMin": settings.get ("lo", -12), "pitchMax": settings.get ("hi", 12),
         "pitchGrid": settings.get ("grid", "off"), "scale": settings.get ("scale", "minpenta"),
         "pitchOn": True, "limiter": True, "smoothLoops": True, "backgroundColor": "#ffffff", "guides": True, "sequenceVisible": True}
    assert len (shapes) == 8 and len (beats) == 8
    return {"app": "WireSampler", "version": 1, "savedAt": "2026-12-24T00:00:00.000Z", "pointsAcross": "sound", "settings": s,
            "shapes": shapes, "sequence": [{"beats": b, "on": True} for b in beats], "selected": [], "shown": 0}


def calm():
    # few shapes, slow and low, long recordings; their copies make the chords, a minor pentatonic keeps them consonant
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    muted = dict (mute=True, volume=0.6)
    shapes = [
        shape (0.30, y (-5), points ((-5, 0), (7, 1)), volume=0.78, fill="#5a203a5a"),
        shape (0.12, y (-12), **muted),
        shape (0.45, y (3), **muted),
        shape (0.62, y (0), points ((7, 0.5), (10, 1.5), (-5, 0)), volume=0.70, fill="#4030606a"),
        shape (0.85, y (-9), **muted),
        shape (0.20, y (10), **muted),
        shape (0.80, y (7), points ((-5, 2)), volume=0.62,
               move=path ([(0, 0.80, y (7)), (11, 0.45, y (7)), (22, 0.80, y (7))], 24)),
        shape (0.55, y (-3), **muted),
    ]
    return session ({"bpm": 66, "grid": "scale", "scale": "minpenta"}, shapes, [8, 8, 6, 8, 8, 6, 8, 8])


def rhythm():
    # every shape on, short recordings cut into pulses; the copies, late by quarters of a beat, fill the grid
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    shapes = [
        shape (0.50, y (0), points ((0, 0.25), (0, 0.75)), volume=0.8, region=(0.0, 0.5)),
        shape (0.15, y (-12), volume=0.82, region=(0.0, 0.25)),
        shape (0.85, y (7), points ((-7, 0.5), (5, 1.0)), volume=0.72, region=(0.0, 0.5)),
        shape (0.30, y (12), points ((-12, 0.25)), volume=0.62, region=(0.25, 0.5), reverse=True),
        shape (0.70, y (0), points ((7, 0.75), (-5, 1.5)), volume=0.74, region=(0.5, 1.0), fill="#70b04020"),
        shape (0.40, y (-5), points ((12, 0.5), (0, 0.25)), volume=0.74, region=(0.0, 0.25)),
        shape (0.60, y (5), points ((0, 0.5)), volume=0.7, region=(0.5, 0.75), reverse=True),
        shape (0.92, y (-7), volume=0.7, region=(0.0, 0.5), fill="#6020a060"),
    ]
    return session ({"bpm": 120, "grid": "off"}, shapes, [1, 1, 2, 1, 1, 2, 1, 2])


def melody():
    # the shapes on a major pentatonic, three of them moving through it, each followed by its copies as a canon
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    tune = lambda xs, steps, dur: path ([(dur * k / len (steps), xs, y (st)) for k, st in enumerate (steps)]
                                        + [(dur * (len (steps) - 0.02) / len (steps), xs, y (steps[-1]))], dur)
    shapes = [
        shape (0.20, y (0), points ((7, 0.5), (-5, 1)), volume=0.76, region=(0.0, 0.5), move=tune (0.20, [0, 4, 7, 9, 7, 4], 6.0)),
        shape (0.10, y (-12), volume=0.72, region=(0.0, 0.5)),
        shape (0.35, y (4), points ((5, 1.5)), volume=0.68, region=(0.0, 0.5)),
        shape (0.50, y (7), points ((-5, 1)), volume=0.7, region=(0.0, 0.5), move=tune (0.50, [7, 9, 12, 9, 4, 2, 4, 7], 8.0)),
        shape (0.65, y (-5), volume=0.68, region=(0.25, 0.75)),
        shape (0.80, y (2), points ((5, 0), (9, 1)), volume=0.66, region=(0.0, 0.5), move=tune (0.80, [2, 0, -3, 0], 4.0)),
        shape (0.90, y (9), points ((-7, 0.5)), volume=0.6, region=(0.0, 0.25)),
        shape (0.42, y (-8), volume=0.64, region=(0.0, 0.5), fill="#50203a5a"),
    ]
    return session ({"bpm": 96, "grid": "scale", "scale": "penta"}, shapes, [2, 3, 2, 4, 2, 3, 2, 4])


def orbit (cx, cy, rx, ry, dur, fx=1, fy=1, phase=0.0, turn=0.25, steps=48):
    """A closed, smooth curve round (cx, cy): fx and fy turns across and up / down in `dur` seconds."""
    at = lambda k: (cx + rx * math.sin (2 * math.pi * (fx * k / steps + phase)),
                    cy + ry * math.sin (2 * math.pi * (fy * k / steps + phase + turn)))
    return path ([(dur * k / steps, *at (k)) for k in range (steps)] + [(dur * 0.999, *at (0))], dur)


def breathe (q, amount, durs):
    """The points going round their places, each at its own pace: the copies never stop changing."""
    out = []
    for pt, phase, dur in zip (q, (0, 0.25, 0.5, 0.75), durs):
        if pt is None:
            out.append (None)
            continue
        cx, cy = (min (E - amount, max (amount, pt[c])) for c in ("x", "y"))
        out.append (orbit (cx, cy, amount, amount, dur, phase=phase, steps=24))
    return out


def extreme():
    # the far end by movement, not by noise: the eight shapes fly round the whole field, each at its own pace, and
    # their copies change pitch and place all the time. Three octaves each way, on the harmonic series so that the
    # flight makes notes
    lo, hi = -36, 36

    def flyer (q, move, amount, durs, **kw):
        return shape (move["x"][0], move["y"][0], q, move=move, vertex=breathe (q, amount, durs), **kw)

    shapes = [
        # low and wide, the ground of the rest
        flyer (points ((7, 0.5), (-5, 0.5)), orbit (0.50, 0.24, 0.42, 0.13, 13), 25, (5, 7, 6, 9),
               volume=0.84),
        # a figure of eight through the middle
        flyer (points ((3, 0.5), (5, 1.5), (-5, 1.25)), orbit (0.50, 0.50, 0.44, 0.26, 9, 1, 2, turn=0),
               30, (3, 4, 5, 3.5), volume=0.76),
        # a chord crossing slowly
        flyer (points ((4, 0.75), (-7, 1.5), (-3, 0.5)), orbit (0.30, 0.58, 0.24, 0.22, 17, phase=0.3), 18,
               (6, 8, 7, 11), volume=0.72),
        # the diver: from the top to the very bottom and back
        flyer (points ((5, 0.25), (-3, 0.75)), orbit (0.72, 0.44, 0.12, 0.42, 7, 2, 1), 20,
               (4, 3, 5, 6), volume=0.76),
        # an echo that travels
        flyer (points ((0, 1)), orbit (0.66, 0.46, 0.28, 0.12, 11, 2, 1, phase=0.6), 18, (4, 6, 5, 7),
               volume=0.74, region=(0.0, 0.5)),
        # small and high, quick turns
        flyer (points ((7, 0.25), (-4, 1)), orbit (0.50, 0.72, 0.40, 0.10, 5, phase=0.5), 20,
               (2, 3, 2.5, 4), volume=0.58),
        # its copies apart, left and right (the fill's hue)
        flyer (points ((-5, 0.5), (5, 1.5)), orbit (0.25, 0.40, 0.20, 0.20, 8, 1, 2, phase=0.15), 22, (3, 5, 4, 6),
               volume=0.74, fill="#6020a0c0"),
        # backwards, the widest circle, against the others
        flyer (points ((5, 0.75), (3, 1.75), (-5, 1.5), (-5, 0.75)), orbit (0.50, 0.50, -0.45, 0.30, 15, phase=0.8),
               25, (7, 5, 9, 6), volume=0.72, reverse=True, fill="#40e0a030"),
    ]
    return session ({"bpm": 140, "grid": "harmonic", "lo": lo, "hi": hi}, shapes, [1, 12, 2, 7, 1, 8, 3, 5], master=0.0)


if __name__ == "__main__":
    os.makedirs (ROOT, exist_ok=True)
    for name, make in (("1 Calm", calm), ("2 Rhythm", rhythm), ("3 Melody", melody), ("4 Extreme", extreme)):
        with open (os.path.join (ROOT, name + ".json"), "w") as f:
            json.dump (make(), f, indent=2)
            f.write ("\n")
        print ("presets/" + name + ".json")
