#!/usr/bin/env python3
# ixi audio — writes Shell's four presets (guide §5 "Presets") to presets/*.json.
# They are Shell sessions (the same keys, in the same order, as Model::toSessionJson) without the per-shape
# `buffer` and without `image`, so loading one keeps every shape's sound and the background image.
# The plugin test checks that Shell writes each one back unchanged (it is a session of the app).
# Usage: python3 scripts/make-presets.py      (then build: the presets go into the binary)
import json, math, os

E = 199.0                      # EDIT_SIZE: the quad's square
ROOT = os.path.join (os.path.dirname (os.path.abspath (__file__)), "..", "presets")


def r4 (v):
    return round (float (v), 4)


def quad (c1=None, c2=None, c3=None, c4=None):
    """The square with its vertices as copies of the loop, each (semitones, beats late); None = in its corner, not heard.
    The nearer its own corner a copy is, the softer: 1 = +12 st on time, 2 = +12 st 2 beats, 3 = -12 st 2 beats, 4 = -12 st on time."""
    q = [0, 0, E, 0, E, E, 0, E]
    for k, c in enumerate ((c1, c2, c3, c4)):
        if c is not None:
            q[2 * k], q[2 * k + 1] = E * c[1] / 2.0, E * (0.5 - c[0] / 24.0)
    return [round (float (x), 2) for x in q]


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
    return {"x": r4 (x), "y": r4 (y), "quad": q or quad(), "volume": r4 (volume), "fill": fill,
            "rotation": round (float (rotation), 1), "detune": 0.0, "moveSpeed": 1.0, "mute": mute, "reverse": reverse, "lock": False,
            "regionStart": r4 (region[0]), "regionEnd": r4 (region[1]),
            "path": move, "vertexPaths": vertex or [None, None, None, None]}


def session (settings, shapes, beats, master=0.0):
    s = {"masterVolumeDb": round (float (master), 1), "bpm": float (settings["bpm"]), "syncToHost": True,
         "pitchMin": settings.get ("lo", -12), "pitchMax": settings.get ("hi", 12),
         "pitchGrid": settings.get ("grid", "off"), "scale": settings.get ("scale", "minpenta"),
         "pitchOn": True, "effectsOn": True, "limiter": True, "smoothLoops": True, "backgroundColor": "#ffffff", "guides": True, "sequenceVisible": True}
    assert len (shapes) == 8 and len (beats) == 8
    return {"app": "Shell", "version": 1, "savedAt": "2026-12-24T00:00:00.000Z", "settings": s,
            "shapes": shapes, "sequence": [{"beats": b, "on": True} for b in beats], "selected": [], "shown": 0}


def calm():
    # few shapes, slow and low, long recordings; their copies make the chords, a minor pentatonic keeps them consonant
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    muted = dict (mute=True, volume=0.6)
    shapes = [
        shape (0.30, y (-5), quad (c4=(-5, 0), c1=(7, 1)), volume=0.78, fill="#5a203a5a"),
        shape (0.12, y (-12), **muted),
        shape (0.45, y (3), **muted),
        shape (0.62, y (0), quad (c1=(7, 0.5), c2=(10, 1.5), c4=(-5, 0)), volume=0.70, fill="#4030606a"),
        shape (0.85, y (-9), **muted),
        shape (0.20, y (10), **muted),
        shape (0.80, y (7), quad (c3=(-5, 2)), volume=0.62,
               move=path ([(0, 0.80, y (7)), (11, 0.45, y (7)), (22, 0.80, y (7))], 24)),
        shape (0.55, y (-3), **muted),
    ]
    return session ({"bpm": 66, "grid": "scale", "scale": "minpenta"}, shapes, [8, 8, 6, 8, 8, 6, 8, 8])


def rhythm():
    # every shape on, short recordings cut into pulses; the copies, late by quarters of a beat, fill the grid
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    shapes = [
        shape (0.50, y (0), quad (c1=(0, 0.25), c4=(0, 0.75)), volume=0.8, region=(0.0, 0.5)),
        shape (0.15, y (-12), volume=0.82, region=(0.0, 0.25)),
        shape (0.85, y (7), quad (c1=(-7, 0.5), c2=(5, 1.0)), volume=0.72, region=(0.0, 0.5)),
        shape (0.30, y (12), quad (c4=(-12, 0.25)), volume=0.62, region=(0.25, 0.5), reverse=True),
        shape (0.70, y (0), quad (c2=(7, 0.75), c3=(-5, 1.5)), volume=0.74, region=(0.5, 1.0), fill="#70b04020"),
        shape (0.40, y (-5), quad (c1=(12, 0.5), c4=(0, 0.25)), volume=0.74, region=(0.0, 0.25)),
        shape (0.60, y (5), quad (c1=(0, 0.5)), volume=0.7, region=(0.5, 0.75), reverse=True),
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
        shape (0.20, y (0), quad (c1=(7, 0.5), c4=(-5, 1)), volume=0.76, region=(0.0, 0.5), move=tune (0.20, [0, 4, 7, 9, 7, 4], 6.0)),
        shape (0.10, y (-12), volume=0.72, region=(0.0, 0.5)),
        shape (0.35, y (4), quad (c2=(5, 1.5)), volume=0.68, region=(0.0, 0.5)),
        shape (0.50, y (7), quad (c3=(-5, 1)), volume=0.7, region=(0.0, 0.5), move=tune (0.50, [7, 9, 12, 9, 4, 2, 4, 7], 8.0)),
        shape (0.65, y (-5), volume=0.68, region=(0.25, 0.75)),
        shape (0.80, y (2), quad (c1=(5, 0), c2=(9, 1)), volume=0.66, region=(0.0, 0.5), move=tune (0.80, [2, 0, -3, 0], 4.0)),
        shape (0.90, y (9), quad (c4=(-7, 0.5)), volume=0.6, region=(0.0, 0.25)),
        shape (0.42, y (-8), volume=0.64, region=(0.0, 0.5), fill="#50203a5a"),
    ]
    return session ({"bpm": 96, "grid": "scale", "scale": "penta"}, shapes, [2, 3, 2, 4, 2, 3, 2, 4])


def orbit (cx, cy, rx, ry, dur, fx=1, fy=1, phase=0.0, turn=0.25, steps=48):
    """A closed, smooth curve round (cx, cy): fx and fy turns across and up / down in `dur` seconds."""
    at = lambda k: (cx + rx * math.sin (2 * math.pi * (fx * k / steps + phase)),
                    cy + ry * math.sin (2 * math.pi * (fy * k / steps + phase + turn)))
    return path ([(dur * k / steps, *at (k)) for k in range (steps)] + [(dur * 0.999, *at (0))], dur)


def breathe (q, amount, durs):
    """The four vertices going round their places, each at its own pace: the copies never stop changing."""
    out = []
    for k, dur in enumerate (durs):
        cx, cy = (min (E - amount, max (amount, c)) for c in q[2 * k: 2 * k + 2])
        out.append (orbit (cx, cy, amount, amount, dur, phase=0.25 * k, steps=24))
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
        flyer (quad (c1=(7, 0.5), c4=(-5, 0.5)), orbit (0.50, 0.24, 0.42, 0.13, 13), 25, (5, 7, 6, 9),
               volume=0.84, rotation=-60),
        # a figure of eight through the middle
        flyer (quad (c1=(3, 0.5), c2=(5, 1.5), c3=(-5, 1.25)), orbit (0.50, 0.50, 0.44, 0.26, 9, 1, 2, turn=0),
               30, (3, 4, 5, 3.5), volume=0.76, rotation=60),
        # a chord crossing slowly
        flyer (quad (c2=(4, 0.75), c3=(-7, 1.5), c4=(-3, 0.5)), orbit (0.30, 0.58, 0.24, 0.22, 17, phase=0.3), 18,
               (6, 8, 7, 11), volume=0.72, rotation=-90),
        # the diver: from the top to the very bottom and back
        flyer (quad (c1=(5, 0.25), c4=(-3, 0.75)), orbit (0.72, 0.44, 0.12, 0.42, 7, 2, 1), 20,
               (4, 3, 5, 6), volume=0.76),
        # an echo that travels
        flyer (quad (c1=(0, 1)), orbit (0.66, 0.46, 0.28, 0.12, 11, 2, 1, phase=0.6), 18, (4, 6, 5, 7),
               volume=0.74, region=(0.0, 0.5)),
        # small and high, quick turns
        flyer (quad (c1=(7, 0.25), c4=(-4, 1)), orbit (0.50, 0.72, 0.40, 0.10, 5, phase=0.5), 20,
               (2, 3, 2.5, 4), volume=0.58, rotation=120),
        # its copies apart, left and right (the fill's hue)
        flyer (quad (c1=(-5, 0.5), c2=(5, 1.5)), orbit (0.25, 0.40, 0.20, 0.20, 8, 1, 2, phase=0.15), 22, (3, 5, 4, 6),
               volume=0.74, rotation=90, fill="#6020a0c0"),
        # backwards, the widest circle, against the others
        flyer (quad (c1=(5, 0.75), c2=(3, 1.75), c3=(-5, 1.5), c4=(-5, 0.75)), orbit (0.50, 0.50, -0.45, 0.30, 15, phase=0.8),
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
