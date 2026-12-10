# chimera-core-uzdoom

[UZDoom](https://github.com/UZDoom/uzdoom), the source port descended from
GZDoom, as a core for [Chimera](https://github.com/ToolAssisted-run/chimera),
for tool-assisted speedruns of Doom-engine games and the ZScript mods made
for them.

**Status: not published.** UZDoom runs inside miniBox's sandbox as one
thread, one tic a frame: the software renderer's 3D view and UZDoom's 2D
layer (status bar, menus, screen wipe) drawn by Mesa's llvmpipe compiled into
the core, sound from the core's own mixer, the controls as Doom's tic
command, saves kept in the machine's memory: Game > Export Save Data... writes
them out, and a project's Saved games slot gives them back. The setting "OpenGL" picks
Mesa's softpipe instead of llvmpipe: slower, with no code made at run time,
for a case llvmpipe gets wrong. `docs/PLAN.md` has what was measured and
what is left.

A project is an IWAD and, after it, any mods (.pk3, .wad, .deh). What the user brings: an IWAD. Freedoom is free; Doom, Doom II, Heretic,
Hexen and the rest are the user's own copies. The core ships no game.

- `docs/PLAN.md` - the decisions and the measurements.
- `docs/BUILDING.md` - how to build and run it.
- `AGENTS.md` - the same, as commands.
- `LICENSE` - GPL-3.0-or-later, and what a build contains.
