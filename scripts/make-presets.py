#!/usr/bin/env python3
# ixi audio — writes Shell's four presets (guide §5 "Presets") to presets/*.json.
# They are Shell sessions (the same keys, in the same order, as Model::toSessionJson) without the per-shape
# `buffer` and without `image`, so loading one keeps every shape's sound and the background image.
# The plugin test checks that Shell writes each one back unchanged (it is a session of the app).
# Usage: python3 scripts/make-presets.py      (then build: the presets go into the binary)
import json, os

E = 199.0                      # EDIT_SIZE: the quad's square
ROOT = os.path.join (os.path.dirname (os.path.abspath (__file__)), "..", "presets")


def r4 (v):
    return round (float (v), 4)


def quad (h1=0, v1=0, h2=0, v2=0, h3=0, v3=0, h4=0, v4=0):
    """The square with each vertex moved in from its corner: the effect's eight values (1H 1V ... 4H 4V)."""
    q = [h1, v1, E - h2, v2, E - h3, E - v3, h4, E - v4]
    return [round (float (x), 2) for x in q]


def y_for (st, lo, hi):
    return r4 ((st - lo) / (hi - lo))


def path (points, duration):
    """A movement path: (t, x, y) points, looped every `duration` seconds."""
    return {"t": [round (float (t), 3) for t, _, _ in points],
            "x": [r4 (x) for _, x, _ in points],
            "y": [r4 (y) for _, _, y in points],
            "duration": round (float (duration), 3)}


def shape (x, y, q=None, volume=0.8, effect="flanger", fill="#00000000", rotation=0.0, mute=False, reverse=False,
           region=(0.0, 1.0), move=None, vertex=None):
    return {"x": r4 (x), "y": r4 (y), "quad": q or quad(), "volume": r4 (volume), "effect": effect, "fill": fill,
            "rotation": round (float (rotation), 1), "mute": mute, "reverse": reverse, "lock": False,
            "regionStart": r4 (region[0]), "regionEnd": r4 (region[1]),
            "path": move, "vertexPaths": vertex or [None, None, None, None]}


def session (settings, shapes, beats, master=0.0):
    s = {"masterVolumeDb": round (float (master), 1), "bpm": float (settings["bpm"]), "syncToHost": True,
         "pitchMin": settings.get ("lo", -12), "pitchMax": settings.get ("hi", 12),
         "pitchGrid": settings.get ("grid", "off"), "scale": settings.get ("scale", "minpenta"),
         "pitchOn": True, "effectsOn": True, "backgroundColor": "#ffffff", "guides": True, "sequenceVisible": True}
    assert len (shapes) == 8 and len (beats) == 8
    return {"app": "Shell", "version": 1, "savedAt": "2026-12-24T00:00:00.000Z", "settings": s,
            "shapes": shapes, "sequence": [{"beats": b, "on": True} for b in beats], "selected": [], "shown": 0}


def calm():
    # few voices, slow and low, long recordings; a minor pentatonic keeps them consonant
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    muted = dict (mute=True, volume=0.6)
    shapes = [
        shape (0.30, y (-5), quad (h1=8, v1=70, h2=20, v2=50, h3=30, v3=6, h4=90), volume=0.78, rotation=-120,
               fill="#5a203a5a"),
        shape (0.12, y (-12), **muted),
        shape (0.45, y (3), **muted),
        shape (0.62, y (0), quad (h1=150, v1=40, v3=170, h4=70, v4=90), volume=0.74, effect="filterdelay",
               rotation=-90),
        shape (0.85, y (-9), **muted),
        shape (0.20, y (10), **muted),
        shape (0.80, y (7), quad (h1=5, v1=40, h2=40, v2=30, h3=40, v3=4, h4=60), volume=0.62, rotation=-150,
               move=path ([(0, 0.80, y (7)), (11, 0.45, y (7)), (22, 0.80, y (7))], 24)),
        shape (0.55, y (-3), **muted),
    ]
    return session ({"bpm": 66, "grid": "scale", "scale": "minpenta"}, shapes, [8, 8, 6, 8, 8, 6, 8, 8])


def rhythm():
    # every voice on, short recordings cut into pulses; beat-repeat and tempo delays keep the grid audible
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    gran = lambda size, amount: quad (h1=size, v1=amount, h4=0)
    shapes = [
        shape (0.50, y (0), gran (90, 160), volume=0.8, effect="granular", region=(0.0, 0.5)),
        shape (0.15, y (-12), volume=0.82, region=(0.0, 0.25)),
        shape (0.85, y (7), quad (h1=60, v1=40, v3=60, h4=110, v4=70), volume=0.72, effect="filterdelay",
               region=(0.0, 0.5)),
        shape (0.30, y (12), gran (40, 180), volume=0.66, effect="granular", region=(0.25, 0.5), reverse=True),
        shape (0.70, y (0), quad (h2=70, v2=60, h3=140, v3=110, h4=90, v4=40), volume=0.74, effect="filterdelay",
               region=(0.5, 1.0), fill="#70b04020"),
        shape (0.40, y (-5), gran (140, 120), volume=0.74, effect="granular", region=(0.0, 0.25)),
        shape (0.60, y (5), quad (h1=40, v1=110, v3=30, h4=80, v4=30), volume=0.7, effect="filterdelay",
               region=(0.5, 0.75), reverse=True),
        shape (0.92, y (-7), volume=0.7, region=(0.0, 0.5), fill="#6020a060"),
    ]
    return session ({"bpm": 120, "grid": "off"}, shapes, [1, 1, 2, 1, 1, 2, 1, 2])


def melody():
    # the shapes on a major pentatonic, three of them moving through it (the grid makes the steps notes)
    lo, hi = -12, 12
    y = lambda st: y_for (st, lo, hi)
    tune = lambda xs, steps, dur: path ([(dur * k / len (steps), xs, y (st)) for k, st in enumerate (steps)]
                                        + [(dur * (len (steps) - 0.02) / len (steps), xs, y (steps[-1]))], dur)
    soft = quad (h1=15, v1=30, h2=25, v2=30, h3=20, v3=8, h4=40)
    shapes = [
        shape (0.20, y (0), soft, volume=0.76, region=(0.0, 0.5), move=tune (0.20, [0, 4, 7, 9, 7, 4], 6.0)),
        shape (0.10, y (-12), volume=0.72, region=(0.0, 0.5)),
        shape (0.35, y (4), quad (h1=40, v1=20, v3=80, h4=80, v4=60), volume=0.68, effect="filterdelay",
               region=(0.0, 0.5)),
        shape (0.50, y (7), soft, volume=0.7, region=(0.0, 0.5), move=tune (0.50, [7, 9, 12, 9, 4, 2, 4, 7], 8.0)),
        shape (0.65, y (-5), volume=0.68, region=(0.25, 0.75)),
        shape (0.80, y (2), soft, volume=0.66, region=(0.0, 0.5), move=tune (0.80, [2, 0, -3, 0], 4.0)),
        shape (0.90, y (9), quad (h1=20, v1=40, h2=10, v2=20, h3=10, v3=5, h4=30), volume=0.6, region=(0.0, 0.25)),
        shape (0.42, y (-8), volume=0.64, region=(0.0, 0.5), fill="#50203a5a"),
    ]
    return session ({"bpm": 96, "grid": "scale", "scale": "penta"}, shapes, [2, 3, 2, 4, 2, 3, 2, 4])


def extreme():
    # the far end: three octaves each way, fast sweeps, dense grains, high feedback, moving squares; -6 dB master
    lo, hi = -36, 36
    y = lambda st: y_for (st, lo, hi)
    sweep = lambda xs, a, b, dur: path ([(0, xs, y (a)), (dur / 2, xs, y (b)), (dur * 0.99, xs, y (a))], dur)
    wob = lambda dur: [path ([(0, 20, 20), (dur / 3, 120, 60), (2 * dur / 3, 60, 150), (dur * 0.99, 20, 20)], dur),
                       None, None, None]
    shapes = [
        shape (0.10, y (24), quad (h1=60, v1=120, h2=150, v2=190, h3=180, v3=190, h4=160, v4=120), volume=0.7,
               effect="granular", rotation=180, fill="#c0e01060"),
        shape (0.90, y (-30), quad (h1=180, v1=180, h2=10, v2=150, h3=190, v3=20, h4=120, v4=170), volume=0.72,
               effect="filterdelay", rotation=150),
        shape (0.50, y (0), quad (h1=150, v1=160, h2=80, v2=190, h3=120, v3=180, h4=200), volume=0.62,
               rotation=180, move=sweep (0.50, -30, 30, 3.0), vertex=wob (2.0)),
        shape (0.25, y (-36), quad (h1=30, v1=60, h2=120, v2=140, h3=90, v3=120, h4=180, v4=40), volume=0.7,
               effect="granular", reverse=True, region=(0.0, 0.1)),
        shape (0.75, y (36), quad (h1=200, v1=150, h2=40, v2=30, h3=100, v3=200, h4=150, v4=50), volume=0.58,
               effect="granular", rotation=-180, fill="#a02060f0"),
        shape (0.35, y (12), quad (h1=40, v1=190, h2=60, v2=120, h3=200, v3=60, h4=140, v4=180), volume=0.62,
               effect="filterdelay", rotation=90, move=sweep (0.35, 30, -20, 5.0), vertex=wob (1.5)),
        shape (0.65, y (-12), quad (h1=10, v1=200, h2=30, v2=180, h3=150, v3=150, h4=200), volume=0.64,
               rotation=120, fill="#d0ff2a00"),
        shape (0.05, y (30), quad (h1=100, v1=200, h2=200, v2=200, h3=200, v3=200, h4=200, v4=200), volume=0.6,
               effect="granular", reverse=True),
    ]
    return session ({"bpm": 168, "grid": "off", "lo": lo, "hi": hi}, shapes, [1, 12, 1, 7, 1, 12, 3, 5], master=-6.0)


if __name__ == "__main__":
    os.makedirs (ROOT, exist_ok=True)
    for name, make in (("1 Calm", calm), ("2 Rhythm", rhythm), ("3 Melody", melody), ("4 Extreme", extreme)):
        with open (os.path.join (ROOT, name + ".json"), "w") as f:
            json.dump (make(), f, indent=2)
            f.write ("\n")
        print ("presets/" + name + ".json")
