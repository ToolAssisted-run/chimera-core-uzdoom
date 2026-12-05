# chimera-core-uzdoom

[UZDoom](https://github.com/UZDoom/uzdoom), the source port descended from
GZDoom, as a core for [Chimera](https://github.com/ToolAssisted-run/chimera),
for tool-assisted speedruns of Doom-engine games and the ZScript mods made
for them.

**Status: first milestone, not published.** UZDoom runs inside miniBox's
sandbox as one thread, one tic a frame, with the software renderer's 3D view
and UZDoom's 2D layer (status bar, menus, screen wipe) drawn by a Mesa
softpipe compiled into the core. There is no sound yet, no package and no
settings: the harnesses in `waterbox/` run it. `docs/PLAN.md` has what was
measured.

What the user brings: an IWAD. Freedoom is free; Doom, Doom II, Heretic,
Hexen and the rest are the user's own copies. The core ships no game.

- `docs/PLAN.md` - the decisions and the measurements.
- `docs/BUILDING.md` - how to build and run it.
- `AGENTS.md` - the same, as commands.
- `LICENSE` - GPL-3.0-or-later, and what a build contains.
