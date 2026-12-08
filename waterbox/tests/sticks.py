#!/usr/bin/env python3
"""sticks.py: a game controller's sticks, turned into the core's controls by
the package's default bindings, move the player the way the keys for the
same direction do (Chimera issue 748).

  sticks.py inputs <default_keybinds.json> <waterbox.config> <dir> [--flip]
      writes <dir>/<run>.txt, the harnesses' input (harness.h) for each run:
      a stick or a key held from frame 40 to frame 49 (ten tics: short
      enough that no turn goes past half a circle). --flip turns every
      analog binding the other way, to see the check fail (run-gate.sh's
      GATE_BREAK=sticks).
  sticks.py check <dir>
      reads <dir>/<run>.gs, each run's Game State at its end, prints one line
      a direction, and exits 1 if any is wrong.

How Chimera turns a stick into a control's value, done the same way here:
Chimera reads a gamepad through SDL and passes each stick on as SDL gives
it, scaled to -10000..10000. SDL's Y axes are negative upwards, so a stick
pushed up is -10000 on LeftThumbY or RightThumbY and a stick pushed right is
+10000 on LeftThumbX or RightThumbX (Chimera's
source/ui/viewmodel/src/gamepads.cpp). The binding then takes off its dead
zone, multiplies by its Mult and by the larger side of the control's range
around its rest value, and rounds (analogValue in
source/ui/viewmodel/src/bindings.cpp).

The checks, against a run with nothing held:
- left stick up: the player moves forward, along the way it faces (and so
  does the Forward key);
- left stick right: the player moves to its right (Strafe Right);
- right stick right: the player turns right, its angle goes down (Turn Right);
- right stick down: the player looks down, its pitch goes up (Look Down).
"""
import json
import math
import struct
import sys

HOLD = (40, 49)
RUNS = {
    "idle": None,
    "stick-left-up": ("X1 LeftThumbY Axis", -10000),
    "key-forward": "P1 Forward",
    "stick-left-right": ("X1 LeftThumbX Axis", 10000),
    "key-strafe-right": "P1 Strafe Right",
    "stick-right-right": ("X1 RightThumbX Axis", 10000),
    "key-turn-right": "P1 Turn Right",
    "stick-right-down": ("X1 RightThumbY Axis", 10000),
    "key-look-down": "P1 Look Down",
}


def analog_value(bind, host, lo, hi, neutral):
    """Chimera's analogValue for a host axis value, no key held."""
    v = host / 10000.0
    dz = bind.get("Deadzone", 0.0)
    if v < -dz:
        v += dz
    elif v < dz:
        v = 0.0
    else:
        v -= dz
    if dz < 1.0:
        v /= 1.0 - dz
    v *= bind.get("Mult", 1.0)
    v *= max(neutral - lo, hi - neutral)
    v += neutral
    # nearbyint: halves to even, as Python's round
    return int(min(max(round(v), min(lo, hi)), max(lo, hi)))


def inputs(keybinds_path, config_path, out, flip):
    keybinds = json.load(open(keybinds_path))
    config = json.load(open(config_path))
    buttons = config["input"]["buttons"]
    axes = config["input"]["axes"]
    analog = keybinds["AllTrollersAnalog"]["UZDoom Controller"]
    for run, what in RUNS.items():
        lines = ["# sticks.py: %s" % run]
        if isinstance(what, tuple):
            host, value = what
            values = []
            for a in axes:
                bind = analog.get(a["name"])
                held = bind is not None and host in [v.strip() for v in bind["Value"].split(",")]
                if held and flip:
                    bind = dict(bind, Mult=-bind.get("Mult", 1.0))
                values.append(analog_value(bind, value, a["min"], a["max"], a["neutral"]) if held else a["neutral"])
            if not any(values):
                sys.exit("%s: no control is bound to %s" % (run, host))
            lines.append("# %s at %d: %s" % (host, value, ", ".join(
                "%s %d" % (a["name"], v) for a, v in zip(axes, values) if v)))
            lines.append("%d %d 0x0 %s" % (HOLD[0], HOLD[1], " ".join(str(v) for v in values)))
        elif what is not None:
            lines.append("%d %d 0x%x" % (HOLD[0], HOLD[1], 1 << buttons.index(what)))
        open("%s/%s.txt" % (out, run), "w").write("\n".join(lines) + "\n")


def state(path):
    # uzdoom-driver.cpp's GameState: 4 int32, then x y z, vx vy vz, angle, pitch (doubles)
    d = open(path, "rb").read()
    x, y, z, vx, vy, vz, angle, pitch = struct.unpack_from("<8d", d, 16)
    return {"x": x, "y": y, "angle": angle, "pitch": pitch}


def check(out):
    s = {run: state("%s/%s.gs" % (out, run)) for run in RUNS}
    idle = s["idle"]
    a = math.radians(idle["angle"])
    forward = (math.cos(a), math.sin(a))
    right = (math.sin(a), -math.cos(a))

    def along(run, v):
        return (s[run]["x"] - idle["x"]) * v[0] + (s[run]["y"] - idle["y"]) * v[1]

    def turned(run):
        return (s[run]["angle"] - idle["angle"] + 180.0) % 360.0 - 180.0

    def looked(run):
        return s[run]["pitch"] - idle["pitch"]

    rows = [
        ("left stick up moves forward", "stick-left-up", "key-forward", lambda r: along(r, forward), 64.0, "units"),
        ("left stick right strafes right", "stick-left-right", "key-strafe-right", lambda r: along(r, right), 16.0, "units"),
        ("right stick right turns right", "stick-right-right", "key-turn-right", lambda r: -turned(r), 10.0, "degrees"),
        ("right stick down looks down", "stick-right-down", "key-look-down", lambda r: looked(r), 5.0, "degrees"),
    ]
    bad = 0
    for text, stick, key, measure, least, unit in rows:
        m_stick, m_key = measure(stick), measure(key)
        good = m_stick >= least and m_key >= least
        bad += not good
        print("%s %s: the stick %.1f %s that way, its key %.1f (at least %g)" % (
            "ok" if good else "WRONG", text, m_stick, unit, m_key, least))
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) >= 5 and sys.argv[1] == "inputs":
        inputs(sys.argv[2], sys.argv[3], sys.argv[4], "--flip" in sys.argv[5:])
    elif len(sys.argv) == 3 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2]))
    else:
        sys.exit(__doc__)
