#!/usr/bin/env python3
"""mouse.py: the mouse, turned into the core's controls by the package's
default bindings, turns and looks as UZDoom's own mouse does (Chimera issue
757, owner 2026-12-09), and adds to what a stick turns.

  mouse.py inputs <default_keybinds.json> <waterbox.config> <dir> [--flip]
      writes <dir>/<run>.txt, the harnesses' input (harness.h) for each run:
      the mouse moved PIXELS a frame, or a stick held, from frame 40 to
      frame 49 (ten tics). --flip turns the mouse's bindings the other way,
      to see the check fail (run-gate.sh's GATE_BREAK=mouse).
  mouse.py check <dir>
      reads <dir>/<run>.gs, each run's Game State at its end, prints one line
      a check, and exits 1 if any is wrong.

How Chimera turns the mouse into a control's value, done the same way here
(source/ui/viewmodel/src/session_vm.cpp, "relative"): with the pointer
captured, how far it moved since the last frame, times the relative mouse
sensitivity (100%), at most 120 pixels either way, is the host's
-10000..10000 (120 pixels the whole way, cut toward zero). The binding then
takes off its dead zone, multiplies by its Mult and by the larger side of
the control's range, and rounds (analogValue in bindings.cpp).

What UZDoom's own mouse does with the same movement, at its defaults
(src/common/engine/d_event.cpp, src/d_main.cpp): a pixel right is
m_sensitivity_x (2) times m_yaw (1) times 16 = 32 of the 65536 a circle has,
to the right; a pixel down the same, with m_sensitivity_y and m_pitch, down.

The checks, against a run with nothing held:
- the mouse moved right turns the player right by UZDoom's amount;
- the mouse moved down looks down by UZDoom's amount;
- the mouse and the right stick together turn by the two added.
"""
import json
import math
import struct
import sys

HOLD = (40, 49)
PIXELS = 10
UZDOOM_UNITS_PER_PIXEL = 2 * 1 * 16  # m_sensitivity_x (or _y) * m_yaw (or m_pitch) * 16
RUNS = {
    "idle": [],
    "mouse-right": [("RMouse X", PIXELS)],
    "mouse-down": [("RMouse Y", PIXELS)],
    "stick-right": [("X1 RightThumbX Axis", 10000)],
    "stick-and-mouse-right": [("X1 RightThumbX Axis", 10000), ("RMouse X", PIXELS)],
}


def relative(pixels, sensitivity=100):
    """Chimera's host value for the pointer moved this many pixels in a frame."""
    v = max(-120.0, min(120.0, pixels * (sensitivity / 100.0))) / 120.0
    return int(v * 10000)  # static_cast<int>: toward zero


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
    return int(min(max(round(v), min(lo, hi)), max(lo, hi)))


def inputs(keybinds_path, config_path, out, flip):
    keybinds = json.load(open(keybinds_path))
    config = json.load(open(config_path))
    axes = config["input"]["axes"]
    analog = keybinds["AllTrollersAnalog"]["UZDoom Controller"]
    for run, held in RUNS.items():
        lines = ["# mouse.py: %s" % run]
        values = [a["neutral"] for a in axes]
        for host, amount in held:
            hit = False
            for i, a in enumerate(axes):
                bind = analog.get(a["name"])
                if bind is None or host not in [v.strip() for v in bind["Value"].split(",")]:
                    continue
                if flip and host.startswith("RMouse"):
                    bind = dict(bind, Mult=-bind.get("Mult", 1.0))
                value = relative(amount) if host.startswith("RMouse") else amount
                values[i] = analog_value(bind, value, a["min"], a["max"], a["neutral"])
                hit = True
            if not hit:
                sys.exit("%s: no control is bound to %s" % (run, host))
        if any(values):
            lines.append("# " + ", ".join("%s %d" % (a["name"], v) for a, v in zip(axes, values) if v))
            lines.append("%d %d 0x0 %s" % (HOLD[0], HOLD[1], " ".join(str(v) for v in values)))
        open("%s/%s.txt" % (out, run), "w").write("\n".join(lines) + "\n")


def state(path):
    # uzdoom-driver.cpp's GameState: 4 int32, then x y z, vx vy vz, angle, pitch (doubles)
    d = open(path, "rb").read()
    x, y, z, vx, vy, vz, angle, pitch = struct.unpack_from("<8d", d, 16)
    return {"angle": angle, "pitch": pitch}


def check(out):
    s = {run: state("%s/%s.gs" % (out, run)) for run in RUNS}
    idle = s["idle"]

    def turned_right(run):
        return -((s[run]["angle"] - idle["angle"] + 180.0) % 360.0 - 180.0)

    def looked_down(run):
        return s[run]["pitch"] - idle["pitch"]

    frames = HOLD[1] - HOLD[0] + 1
    uzdoom = frames * PIXELS * UZDOOM_UNITS_PER_PIXEL * 360.0 / 65536.0
    both = turned_right("stick-right") + turned_right("mouse-right")
    rows = [
        ("the mouse moved right turns right as UZDoom's mouse", turned_right("mouse-right"), uzdoom, "UZDoom's"),
        ("the mouse moved down looks down as UZDoom's mouse", looked_down("mouse-down"), uzdoom, "UZDoom's"),
        ("the mouse and the right stick together turn by both", turned_right("stick-and-mouse-right"), both,
         "the stick's and the mouse's added"),
    ]
    bad = 0
    for text, got, want, what in rows:
        good = abs(got - want) < 0.01 and got > 1.0
        bad += not good
        print("%s %s: %.3f degrees, %s %.3f (%d pixels a frame for %d frames)" % (
            "ok" if good else "WRONG", text, got, what, want, PIXELS, frames))
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) >= 5 and sys.argv[1] == "inputs":
        inputs(sys.argv[2], sys.argv[3], sys.argv[4], "--flip" in sys.argv[5:])
    elif len(sys.argv) == 3 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2]))
    else:
        sys.exit(__doc__)
