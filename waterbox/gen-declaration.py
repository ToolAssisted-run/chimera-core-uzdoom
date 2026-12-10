#!/usr/bin/env python3
"""gen-declaration.py - writes the package's declarations from one place:
waterbox.config, file_slots.json, default_keybinds.json and
languages/<code>.json (from texts.py). The controls' names and order are the
driver's (uzdoom-driver.cpp), checked here against it.

Usage: gen-declaration.py [--check]   (--check: fail if a file would change)"""
import json
import os
import re
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import texts  # noqa: E402

# ---- the controls: the driver's tables ----
src = open(os.path.join(here, "uzdoom-driver.cpp"), encoding="utf-8").read()


def table(name):
    m = re.search(r"const char \*const %s\[[A-Z_]+\] = \{(.*?)\};" % name, src, re.S)
    return re.findall(r'"([^"]+)"', m.group(1))


buttons = table("uz_button_names")
axes_names = table("uz_axis_names")
mins = [int(x) for x in re.search(r"k_axis_min\[UZ_AXIS_COUNT\] = \{([^}]*)\}", src).group(1).split(",")]
maxs = [int(x) for x in re.search(r"k_axis_max\[UZ_AXIS_COUNT\] = \{([^}]*)\}", src).group(1).split(",")]

MNEMONICS = {
    "Fire": "F", "Alt Fire": "A", "Use": "U", "Jump": "J", "Crouch": "C", "Run": "R", "Reload": "r", "Zoom": "z",
    "User 1": "a", "User 2": "b", "User 3": "c", "User 4": "d", "Turn 180": "T",
    "Forward": "^", "Backward": "v", "Strafe Left": "<", "Strafe Right": ">", "Turn Left": "{", "Turn Right": "}",
    "Look Up": "u", "Look Down": "n",
    "Next Weapon": "]", "Previous Weapon": "[", "Next Item": ")", "Previous Item": "(", "Use Item": "I", "Drop Item": "D",
    "Slot 1": "1", "Slot 2": "2", "Slot 3": "3", "Slot 4": "4", "Slot 5": "5", "Slot 6": "6", "Slot 7": "7",
    "Slot 8": "8", "Slot 9": "9", "Slot 0": "0",
    "Menu": "M", "Enter": "E", "Up": "u", "Down": "d", "Left": "l", "Right": "r", "Yes": "y", "No": "n",
    "Automap": "m", "Pause": "p",
}
HEADERS = {"P1 Forward Speed": "Fwd", "P1 Side Speed": "Side", "P1 Turn Speed": "Turn", "P1 Look Speed": "Look",
           "P1 Fly Speed": "Fly", "P1 Weapon Slot": "Wpn", "P1 Mouse Turn": "MTurn", "P1 Mouse Look": "MLook"}
for b in buttons:
    assert b.replace("P1 ", "", 1) in MNEMONICS, b
player = [b for b in buttons if b.startswith("P1 ")] + axes_names

config = {
    "coreName": "UZDoom",
    "kind": "game",
    "systemId": "UZDOOM",
    "systemNames": {"UZDOOM": "UZDoom (Doom-engine games)"},
    "author": "id Software (Doom); ZDoom by Randy Heit et al.; GZDoom by Christoph Oelckers et al.; "
              "UZDoom by its maintainers and contributors; chimera port by Sergio Martin",
    "url": "https://github.com/ToolAssisted-run/chimera-core-uzdoom",
    "runsOn": ["windows-x86_64", "linux-x86_64"],
    "deterministic": True,
    "_memory_note": "[sbrk, sealed, invisible, plain, mmap] MiB: the engine's heap (its data, the level, ZScript's "
                    "objects, Mesa's) on sbrk; musl's large allocations, the engine's stack and LLVM's code on mmap. "
                    "The engine loads everything before the seal, so a state carries what the game and llvmpipe wrote "
                    "since: 72 MB on Freedoom MAP01 (docs/PLAN.md).",
    "memoryLayoutMiB": [1024, 4, 16, 16, 2048],
    "video": {
        "_comment": "UZDoom's software renderer draws the 3D view; its OpenGL backend, on Mesa's llvmpipe compiled into "
                    "the core, draws the status bar, menus and wipe over it. 320x200 or 640x400 (the Picture size "
                    "setting), shown at 4:3.",
        "width": 640, "height": 400, "virtualWidth": 320, "virtualHeight": 240,
        "vsyncNumerator": 35, "vsyncDenominator": 1, "getBgra": "GetVideoBgra",
    },
    "audio": {
        "_comment": "The core's own mixer (the sound effects, the music through ZMusic's OPL synthesizer), one tic of it "
                    "a frame: 1260 stereo samples at 44100 Hz.",
        "rate": 44100, "samplesPerFrame": 2048, "channels": 2, "get": "GetAudio",
    },
    "lag": {"inputWasRead": "InputWasRead"},
    "input": {
        "name": "UZDoom Controller",
        "_comment": "The tic command (owner, 2026-12-06): Forward, Side, Turn, Look and Fly Speed are its values (a "
                    "movement button counts only while its axis is 0, at the speed UZDoom's keys give, doubled by Run), "
                    "the first thirteen buttons its bits; the weapon and inventory controls UZDoom's own commands, sent "
                    "on the frame they are pressed (the Weapon Slot axis on the frame it changes to a slot, 10 being "
                    "slot 0); the console's controls are the menu's keys. Mouse Turn and Mouse Look (owner, 2026-12-09) are "
                    "added to the turn and look the tic would have without them.",
        "buttons": buttons,
        "axes": [{"name": n, "min": mins[i], "max": maxs[i], "neutral": 0, "header": HEADERS[n]} for i, n in enumerate(axes_names)],
        "mnemonics": MNEMONICS,
        "players": [player],
        "tastudioColumns": ["P1 Fire", "P1 Use", "P1 Run", "P1 Forward", "P1 Backward", "P1 Strafe Left", "P1 Strafe Right",
                            "P1 Turn Left", "P1 Turn Right", "P1 Forward Speed", "P1 Side Speed", "P1 Turn Speed",
                            "P1 Weapon Slot"],
    },
    "settings": [
        {"name": "skill", "display": "setting.skill", "type": "enum", "options": ["1", "2", "3", "4", "5"], "default": "4",
         "description": "setting.skill.about", "optionLabels": {n: "setting.skill.option." + n for n in "12345"}},
        {"name": "startMap", "display": "setting.startmap", "type": "string", "default": "",
         "description": "setting.startmap.about"},
        {"name": "compatibility", "display": "setting.compatibility", "type": "enum",
         "options": [str(i) for i in range(9)], "default": "0", "description": "setting.compatibility.about",
         "optionLabels": {str(i): "setting.compatibility.option.%d" % i for i in range(9)}},
        {"name": "rngSeed", "display": "setting.rngseed", "type": "uint", "default": 0, "min": 0, "max": 2147483647,
         "description": "setting.rngseed.about"},
        {"name": "picture", "display": "setting.picture", "type": "enum", "options": ["320x200", "640x400"],
         "default": "320x200", "description": "setting.picture.about"},
        {"name": "renderer", "display": "setting.renderer", "type": "enum", "options": ["paletted", "truecolor"],
         "default": "paletted", "description": "setting.renderer.about",
         "optionLabels": {"paletted": "setting.renderer.option.paletted", "truecolor": "setting.renderer.option.truecolor"}},
        {"name": "opengl", "display": "setting.opengl", "type": "enum", "options": ["llvmpipe", "softpipe"],
         "default": "llvmpipe", "description": "setting.opengl.about"},
    ],
}

slots = {
    "_comment": "A project of this core is a game: its IWAD (the game's main data file) and the files loaded after it.",
    "slots": [
        {"id": "iwad", "title": "slot.iwad", "min": 1, "max": 1, "formats": ["wad", "iwad", "ipk3", "ipk7", "pk3", "pk7"],
         "help": "slot.iwad.help"},
        {"id": "files", "title": "slot.files", "min": 0, "max": -1,
         "formats": ["pk3", "wad", "pk7", "zip", "7z", "deh", "bex"], "help": "slot.files.help"},
        # the saved games Export Save Data writes, given back (Chimera issue 790); a zip of
        # them is opened by Chimera, which gives the core each file under its own name
        {"id": "savedata", "title": "slot.savedata", "min": 0, "max": -1, "formats": ["zds"],
         "help": "slot.savedata.help"},
    ],
}

KEYS = {
    "P1 Fire": "Ctrl, WMouse L, X1 RightTrigger", "P1 Alt Fire": "WMouse R, X1 LeftTrigger", "P1 Use": "E, Space, X1 A",
    "P1 Jump": "Q, X1 B", "P1 Crouch": "C", "P1 Run": "Shift, X1 LeftThumb", "P1 Reload": "R, X1 X", "P1 Zoom": "Z",
    "P1 Turn 180": "X",
    "P1 Forward": "W, Up", "P1 Backward": "S, Down", "P1 Strafe Left": "A", "P1 Strafe Right": "D",
    "P1 Turn Left": "Left", "P1 Turn Right": "Right", "P1 Look Up": "PageUp", "P1 Look Down": "PageDown",
    "P1 Next Weapon": "Slash, X1 Y, WMouse WheelDown", "P1 Previous Weapon": "Backslash, WMouse WheelUp",
    "P1 Next Item": "RightBracket, X1 RightShoulder", "P1 Previous Item": "LeftBracket, X1 LeftShoulder",
    "P1 Use Item": "Backspace, X1 RightThumb", "P1 Drop Item": "Delete",
    "P1 Slot 1": "Number1", "P1 Slot 2": "Number2", "P1 Slot 3": "Number3", "P1 Slot 4": "Number4", "P1 Slot 5": "Number5",
    "P1 Slot 6": "Number6", "P1 Slot 7": "Number7", "P1 Slot 8": "Number8", "P1 Slot 9": "Number9", "P1 Slot 0": "Number0",
    "Menu": "Escape, X1 Start", "Enter": "Enter", "Up": "Up, X1 DpadUp", "Down": "Down, X1 DpadDown",
    "Left": "Left, X1 DpadLeft", "Right": "Right, X1 DpadRight", "Yes": "Y", "No": "N", "Automap": "Tab, X1 Back", "Pause": "Pause",
}
# Chimera gives a stick's Y axis as SDL does: negative when the stick is pushed
# up (Chimera's source/ui/viewmodel/src/gamepads.cpp). The tic command's
# forward and look values are positive forward and up, so both Y bindings are
# negative; X is positive right, as is the command's side value, and the turn
# value is positive left (Chimera issue 748: before, Y was positive, and up
# walked back and down looked up). tests/sticks.py checks each direction.
ANALOG = {
    "P1 Forward Speed": {"Value": "X1 LeftThumbY Axis", "Mult": -0.4, "Deadzone": 0.1},
    "P1 Side Speed": {"Value": "X1 LeftThumbX Axis", "Mult": 0.4, "Deadzone": 0.1},
    "P1 Turn Speed": {"Value": "X1 RightThumbX Axis", "Mult": -0.04, "Deadzone": 0.1},
    "P1 Look Speed": {"Value": "X1 RightThumbY Axis", "Mult": -0.02, "Deadzone": 0.1},
    # UZDoom's own mouse (chimera#757, owner 2026-12-09): at its defaults (m_sensitivity_x and _y 2, m_yaw and
    # m_pitch 1, times 16: d_event.cpp, d_main.cpp) a pixel turns or looks 32 of the 65536 a circle has. Chimera
    # pushes a control all the way at 120 pixels in a frame (at its mouse sensitivity of 100%), so the multiplier
    # is 32 * 120 / 32768; negative, as right turns the command's way down and down looks its way down.
    # tests/mouse.py checks it.
    "P1 Mouse Turn": {"Value": "RMouse X", "Mult": -0.1171875, "Deadzone": 0.0},
    "P1 Mouse Look": {"Value": "RMouse Y", "Mult": -0.1171875, "Deadzone": 0.0},
}
keybinds = {
    "_comment": ["The proposal of docs/PLAN.md (owner, 2026-12-06): the left stick moves and strafes, the right stick turns "
                 "and looks, the triggers fire, A uses, B jumps, X reloads, Y takes the next weapon, the bumpers choose the "
                 "item and the right stick's click uses it, the left stick's click runs, Back is the automap and Start the "
                 "menu; on the keyboard UZDoom's own keys (WASD, the arrows to turn, Ctrl and the mouse to fire, E and Space "
                 "to use, Shift to run, 1-0 for the weapons, [ and ] for the items, Tab, Escape).",
                 "The mouse as UZDoom's own (owner, 2026-12-09, chimera#757): its movement turns and looks (Mouse Turn and "
                 "Mouse Look, at UZDoom's speed) once Chimera captures it, and its wheel takes the next weapon down and the "
                 "previous one up."],
    "AllTrollers": {"UZDoom Controller": {b: KEYS[b] for b in buttons if b in KEYS}},
    "AllTrollersAutoFire": {"UZDoom Controller": {}},
    "AllTrollersAnalog": {"UZDoom Controller": ANALOG},
}

outputs = {
    "waterbox.config": json.dumps(config, indent=2, ensure_ascii=False) + "\n",
    "file_slots.json": json.dumps(slots, indent=2, ensure_ascii=False) + "\n",
    "default_keybinds.json": json.dumps(keybinds, indent=2, ensure_ascii=False) + "\n",
}
for lang in texts.LANGUAGES:
    outputs["languages/%s.json" % lang] = json.dumps(
        {"texts": {k: v[lang] for k, v in sorted(texts.T.items())}}, indent="\t", ensure_ascii=False) + "\n"

check = "--check" in sys.argv
changed = []
for name, body in outputs.items():
    path = os.path.join(here, name)
    old = open(path, encoding="utf-8").read() if os.path.exists(path) else None
    if old != body:
        changed.append(name)
        if not check:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w", encoding="utf-8").write(body)
if check and changed:
    print("gen-declaration: out of date: " + ", ".join(changed))
    sys.exit(1)
print("gen-declaration: %d files%s" % (len(outputs), (", written: " + ", ".join(changed)) if changed and not check else ""))
