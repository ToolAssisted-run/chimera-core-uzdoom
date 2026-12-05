# chimera-core-uzdoom: plan and decisions

Dated entries; the newest decisions are at the end of each section.

## The request (2026-12-05)

Chimera issue 694 asked for UZDoom, the GZDoom-derived source port, so that
mods written in ZScript can be played as tool-assisted speedruns. The
requester named the mods: Reelism 2 first, After Doom as well. The owner
chose the core on 2026-12-05 and approved a first milestone:

- UZDoom running inside miniBox as one thread, with the software renderer's
  3D view and the 2D layer (status bar, menus, screen wipe) drawn by a Mesa
  softpipe compiled into the core, and no sound yet;
- then the size of a savestate and the speed of saving and loading, with
  Freedoom and with one heavy ZScript mod.

Those numbers decide whether the rest is worth doing. This file records the
milestone; nothing of it is published.

## Feasibility (2026-12-05)

From upstream's source at f7b7f0cf (2026-12-05), the commit the core pins:

- **Licence.** GPL-3.0-or-later for the engine; its bundled libraries keep
  their own free licences (extern/uzdoom/docs/licenses). The assets under
  wadsrc_bm, wadsrc_widepix and wadsrc_extra/nonfree are based on commercial
  games and are not built (BUILD_NONFREE off). This repository is GPL-3.0
  too (LICENSE).
- **One thread.** The threads UZDoom starts and how each is gone: the
  software renderer's drawer threads and scene threads run on the main
  thread (patch 0006); the hardware renderer's BSP worker pool has no thread
  (0006); OpenAL's stream thread is not built (NO_OPENAL); OpenMP is not used
  (NO_OPENMP). `pthread_create` is wrapped to abort the machine, so a thread
  that started anyway would be seen, not hidden.
- **The picture.** The software renderer draws only the 3D view into a
  canvas; the status bar, menus, console, wipe and final palette step are
  UZDoom's 2D layer, which only its OpenGL, GLES or Vulkan backends draw
  (src/rendering/swrenderer/r_swscene.cpp). The core uses the OpenGL backend
  on a 3.3 core context from Mesa 24.0.9's softpipe behind OSMesa, compiled
  into the core (waterbox/setup-mesa.sh, chimera-core-rsdkv4's recipe).
- **No JIT.** ZScript is interpreted (HAVE_VM_JIT off, patch 0001).
- **No network.** The UDP game code is not built (patch 0005: every socket
  call is compiled out, and -host and -join stop the machine with a
  message), the ZScript debug server is not built (0001, 0002), the
  statistics sender is off upstream, the updater is Windows-only upstream,
  and the Steam and GOG folder searches are the core's own empty answers
  (waterbox/platform/chimera_system.cpp).

## How the core is built (2026-12-05)

- **The engine is a library.** Patch 0001 adds `CHIMERA_CORE` to UZDoom's
  CMake: the executable becomes a static library, and the platform layer
  (src/common/platform/posix/sdl) is replaced by the core's,
  waterbox/platform: no SDL, no window, no sound device, no launcher. The
  same CMake builds the native reference (the host's compiler) and the guest
  (waterbox/guest-toolchain.cmake, miniBox's musl and libstdc++); the guest
  imports lemon and re2c from the native build. waterbox/build-core.sh
  links each.
- **One frame at a time.** UZDoom's main loop owns the program. The engine
  runs on a stack of its own (waterbox/coroutine.c, chimera-core-fheroes2's)
  and gives control back where a frame ends: when a picture is finished (the
  OpenGL swap) or when it would wait for its next tic. Init runs the engine
  until it leaves its startup, so everything it loads is in the sealed
  baseline and in no savestate.
- **Time is the machine's.** The clock moves only between frames, by one tic.
  A tic is 28571429 ns (1/35 s rounded up), so whole tics of the clock are
  whole tics of the engine's own arithmetic (src/common/utility/i_time.cpp)
  for millions of tics; the clock starts at one second because the engine
  takes a zero for "not started". Patch 0003 makes every wait a frame: the
  wait for the next tic, I_WaitVBL, the tic-stability busy wait and the
  frame-rate limiter. `time()` is the sandbox's clock start plus the
  machine's clock (ZScript's SystemTime reads it).
- **The wipe is stepped** (patch 0004), as DSDA's melt: one step a frame,
  the game's time frozen, so its frames are frames no input reaches.
- **Every frame is drawn**, turbo too: what the software renderer marks (the
  automap's seen lines, the sectors drawn) can be read by a mod. Turbo will
  only skip reading the picture.
- **Files.** The machine's files are a flat set of names (uzdoom.pk3,
  game_support.pk3, the IWAD, the mods). No configuration file is read or
  written: the settings are the command line. `mkdir`, `access`, `getcwd`,
  `unlink`, `remove` and `rename` are answered by the core
  (platform/chimera_seams.c): nothing is made, removed or renamed.
- **Input, for this milestone,** is 32 controls, each a key of UZDoom's
  default bindings (uzdoom-driver.cpp); a frame's changes become key presses
  and releases that the engine reads before it builds the tic's command, so
  the input of a frame is that frame's tic.
- **For this milestone** the arguments come from a mounted file,
  uzdoom-args.txt, one per line; the package's settings replace it later.

## Measured (2026-12-05)

On jaffanator01 (256 cores, AMD), in Chimera's Ubuntu 24.04 container,
while the machine's load average was about 260: every time here is slower
than on an idle machine. The picture is 320x200 with the 3D view at 320x200
(vid_scalefactor 1), the 8-bit software renderer (vid_rendermode 0). A state
is miniBox's whole-machine savestate (the pages written since the seal),
taken by waterbox/run-wbx.c the way Chimera takes one; "save" and "load" are
the mean of five, with the fastest in brackets.

**Freedoom 2 (0.13.0, freedoom2.wad), MAP01, played** (`+map MAP01`,
waterbox/tests/walk.txt: walking, turning, firing, using):

| frame | state | save | load |
|---|---|---|---|
| 175 | 38.2 MB | 16.0 ms (6.9) | 4.8 ms (4.6) |
| 350 | 45.4 MB | 9.1 ms (7.7) | 6.3 ms (5.5) |
| 525 | 47.4 MB | 8.1 ms (7.6) | 5.6 ms (5.4) |
| 700 | 47.7 MB | 8.6 ms (7.8) | 5.5 ms (5.4) |
| 1050 | 47.9 MB | 8.6 ms (7.8) | 5.7 ms (5.5) |

The title demo (no input) is the same: 47.8 MB at frame 1050, 8.1 ms to
save, 5.8 ms to load. Init takes 10.4 s in the sandbox (8.6 s native), the
seal 0.34 s.

**Reelism 2 TURBO Expansion Pack 1 v2.22** (reelism2_x1_v2.22.pk3, SHA-1
291f218ba086b17a5356a6940417fd7e56133bed, from reelism.dog; kept on
jaffanator01 only, see "Content") with DOOM2.WAD (the owner's, local only):

| frame | state | save | load |
|---|---|---|---|
| 175 | 79.8 MB | 25.0 ms (11.2) | 9.4 ms (9.2) |
| 525 | 79.9 MB | 11.2 ms (10.9) | 9.0 ms (8.7) |
| 1050 | 80.9 MB | 12.3 ms (11.4) | 9.5 ms (9.1) |

Into a round (waterbox/tests/fight.txt: fire held, moving and turning; the
round's reels rolled and the Imp Encounter slot spawning monsters by frame
2100), 2800 frames: 81.0 MB at 1400, 81.4 MB at 2100, 82.2 MB at 2800,
saved in 11.4 to 11.9 ms (fastest 9.2 to 11.2), loaded in 9.9 ms (fastest
8.1 to 9.1); 2.0 frames a second over the whole run.

With freedoom2.wad instead of DOOM2.WAD it runs too: 81.2 MB at frame 1050,
12.1 ms to save, 9.2 ms to load. Init takes 13.2 s.

**Where a state's pages are** (tools/state-pages.py, frame 700): Freedoom
MAP01 43.0 MB of heap (sbrk), 2.5 MB of mmap arena, 2.1 MB of the two
stacks, 0.4 MB of the image's data; Reelism 2 73.1 MB of heap, 4.4 MB of
mmap. The engine loads everything before the seal; what a state carries is
what the game wrote since - the level, its actors, ZScript's objects - and
Mesa's per-frame memory.

**Frames per second** (one tic a frame; 35 is real time): Freedoom 3.0 in
the sandbox, 3.1 to 3.4 native; Reelism 2 2.0 to 2.2 in the sandbox, 2.5
native. A sampling profile of the native frames (UZ_PROFILE,
tools/profile-report.py) puts about 90% of the time in softpipe's shader
interpreter (tgsi_exec: fetch_src_file_channel 28%, exec_instruction 12%,
fetch_source 10%...): UZDoom's 2D layer draws the 3D view as a full-screen
textured quad through its general shader, then a full-screen present pass,
and softpipe interprets every pixel of both. At 640x400 it was 1.8 frames a
second. For comparison only, the same native build linked against the
system's Mesa 25.1.7 llvmpipe with one thread (LP_NUM_THREADS=0) ran the
same scene at 27.7 frames a second, 8 times softpipe; that is not the
core's Mesa and is not a measurement of a core.

**Proved:**

- native and sandbox draw the same pictures and run the same tics: the
  digest every 35 frames agrees for 700 frames of Freedoom MAP01 and at
  frame 175 of Reelism 2;
- rerecord: saving and loading the whole machine before every one of 140
  frames changes nothing;
- session: a state saved at frame 70 and loaded into a new host finishes the
  run identically;
- one thread: `pthread_create` aborts the machine, and no run aborted;
- one tic a frame: gametic advances by one every frame of play, and the
  frames where no tic runs count as lag (44 at Reelism 2's start, where its
  screen wipe is; that these 44 are exactly the wipe was not checked).

**Not proved:** no Chimera package or frontend run exists yet (no
declarations, no settings: the harnesses run the core); no turbo test; no
leg was broken on purpose; Windows and macOS not tried; Mesa's guest build
still has 13 %fs references an Intel Mac cannot run (wbx-tp-rewrite), as it
is built without -mno-tls-direct-seg-refs; After Doom not tried.

## Content (2026-12-05)

- **Freedoom 0.13.0** (BSD), from its GitHub release
  (freedoom-0.13.0.zip, SHA-256
  3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59): free
  for CI.
- **Reelism 2** (by 300 POUNDS: Kinsie, Shadsy, Techokami), downloaded from
  its own site, reelism.dog. Its text file allows redistribution with the
  text file unchanged and reuse of its contents, and says it holds material
  from commercial games. It asks for DOOM2 and the latest UZDoom; it also
  runs on freedoom2.wad here. Kept on jaffanator01 only until the owner
  decides whether CI may fetch it.
- **After Doom** (a Doom II map pack by 00_Zombie_00, on ModDB): not
  downloaded; its pages could not be reached from here, and its terms are
  not known.
- Commercial IWADs (DOOM2.WAD) are the owner's, on jaffanator01, local only.

## The controls, proposed (2026-12-05)

This milestone's 32 controls are keys of UZDoom's default bindings, which is
enough to play and to measure but not to make a TAS: a key gives the
binding's fixed speed and turn, and weapons, inventory and menus go through
the bindings too. Proposed for the next milestone, as DSDA's core does for
Doom's tic command, but through UZDoom's own commands:

- **Movement as the tic command's values**, per player: Forward and Side as
  axes (-50..50 walking, the full byte range for what demos and mods allow),
  Turn as an axis (the angle change of the tic, 16 bits), Look (pitch) as an
  axis, and buttons Fire, Alt Fire, Use, Jump, Crouch, Run, Reload, Zoom,
  User 1-4 - each a bit of the command's buttons (BT_*). They are written
  into the command G_BuildTiccmd builds, so a frame's input is exactly that
  tic's command, the key bindings left out of it.
- **Weapons and items as commands**: Weapon Slot (an axis, 0 for none,
  1-10 the slot), Next/Previous Weapon, Next/Previous Item, Use Item, Drop
  Item, each sent as the network command the engine itself sends
  (DEM_WEAPSELECT and its kin, DEM_INVUSE, DEM_INVDROP), which demos and
  netgames already carry.
- **Menus and the rest as keys**: Menu (Escape), Enter, Up, Down, Left,
  Right, Yes, No, Automap, Pause, Console stays off.
- **A mod's own commands** (DEM_NETEVENT, a ZScript NetworkProcess): a
  setting per package or per game naming the events a mod uses, each a
  button; for Reelism 2, its menus are plain keys.
- **Default bindings for a game controller**: left stick Forward/Side,
  right stick Turn/Look, right trigger Fire, left trigger Alt Fire, A Use, B
  Jump, X Reload, Y Next Weapon, bumpers Previous/Next Item, right stick
  click Use Item, left stick click Run, D-pad Up/Down Weapon Slot
  next/previous, Back Automap, Start Menu; on the keyboard, UZDoom's own
  defaults (WASD, arrows, Ctrl, Space, E, 1-0, [ ], Enter, Tab, Escape).

## Next

1. The renderer's speed, which is the owner's to decide (the report's
   question): softpipe is about 3 frames a second here.
2. Sound: UZDoom's mixer (ZMusic and the sound renderer) run for exactly one
   tic's samples each frame, as the DSDA core does.
3. The package: waterbox.config, file slots (IWAD as firmware or game file,
   the mods), settings in place of uzdoom-args.txt, the controls above, the
   memory domains, the gate (run-gate.sh) and the frontend gate.
4. Saves made in the game (G_DoSaveGame) kept in the machine's memory; the
   console's quit and every exit kept from ending the machine.
