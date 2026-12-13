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

## The owner's decisions (2026-12-06)

- **The renderer is Mesa's llvmpipe** compiled into the core, pinned to one
  CPU and SSE2, as chimera-core-supermodel has it (owner, 2026-12-06).
- **The controls are the tic command** and the engine's commands, with the
  controller's defaults above (owner, 2026-12-06).
- Reelism 2 stays on jaffanator01 only; After Doom stays untried unless it
  is sent (decided by the session that maintains Chimera, 2026-12-06, on
  this core's recommendation).

## The second round (2026-12-06)

- **llvmpipe.** waterbox/build-llvm.sh (LLVM 18.1.8, no threads, X86 only)
  and waterbox/setup-mesa.sh with mesa-patches/0001 (one baseline x86-64
  CPU, one processor: no rasteriser thread) and 0002, both from
  chimera-core-supermodel; platform/jit-symbols.c answers LLVM's dlopen and
  dlsym; the native reference links the sandbox's own math functions
  (make-native-libm.sh). Mesa's shader disk cache is off and every Mesa
  variable of the host's environment is cleared before the context is made
  (chimera_osmesa.c): the cache is a folder of the host's and starts a
  thread. The core declares miniBox's machine specification version 3,
  whose mmap keeps an address hint only where the pages are free (LLVM's
  code generator asks for the pages next to its last ones) - and from
  2026-12-07 the host can see that it does (below).
- **Sound** (patch 0009, platform/chimera_sound.cpp): a mixer of the core's
  own in place of OpenAL. The driver asks for one tic of sound at the end of
  each frame, 1260 stereo samples at 44100 Hz; a sound that reaches its end
  in a mix is reported ended at the next tic, so whether a sound still plays
  (which ZScript can ask) follows from the frames and nothing else. Music is
  ZMusic's OPL synthesizer (FluidSynth, the default, starts a thread).
  Simple stereo placement from UZDoom's own rolloff; no reverb or Doppler.
- **rand.** UZDoom picks a sound of a random set with the C library's rand()
  (s_sound.cpp) and seeds it at startup: glibc's and musl's sequences
  differ, and with them which pistol sound played, how long it lasted, and
  from there which sounds started later. rand and srand are musl's in both
  builds (chimera_seams.c).
- **The controls** (patch 0008, uzdoom-driver.cpp): 47 buttons and 6 axes.
  Forward, Side, Turn, Look and Fly Speed are the tic command's values;
  the movement buttons give UZDoom's key speeds while their axis is 0; Fire,
  Alt Fire, Use, Jump, Crouch, Run, Reload, Zoom, User 1-4 and Turn 180 are
  the command's bits; Next/Previous Weapon, Slot 1-0 and the Weapon Slot
  axis send DEM_WEAPSELECT on the frame they are pressed; the item controls
  run UZDoom's invnext, invprev, invuse and invdrop at the tic; the
  console's controls (Menu, Enter, the arrows, Yes, No, Automap, Pause) are
  key presses. Enter is unbound from Use Item.
- **The project**: an IWAD slot (one file) and a Mods slot (any number, in
  load order; .deh and .bex go to -deh); settings skill, startMap,
  compatibility (UZDoom's compatmode), rngSeed, picture (320x200 or
  640x400) and renderer (paletted or true colour). The engine's data
  (uzdoom.pk3, game_support.pk3) are the package's assets. A Game State
  domain holds the tic, the level's time and tallies, and the player's
  health, position, velocity and angles.
- **What the game writes** (saves, a mod's autosaves) are files in the
  machine's memory (chimera_seams.c: fopen for writing, rename, remove,
  scandir, stat): written, read back, listed by the load menu, and carried
  by every savestate. Before, a mod's autosave failed with "Save failed".
- **musl's realloc and mremap** (withdrawn 2026-12-07): a wrapper kept
  mremap from the machine after a crash in Reelism 2's serializer; the
  crash was the version-2 mmap (below), and the wrapper is gone.
- **The gates**: waterbox/run-gate.sh (native=sandbox, sound, controls,
  rerecord, session, clock, refusals, and Reelism 2 where its files are
  given) and waterbox/tests/run-frontend.sh (the package, Chimera's
  contract tests, chimera-run from a movie, Chimera's window headless: the
  project, the core's refusal, the bindings, nothing written outside its
  folder). GATE_BREAK=all and FRONTEND_BREAK=1 break every leg on purpose.

## Measured on llvmpipe (2026-12-06 and 07)

jaffanator01, the load average between 100 and 260; 320x200, paletted.

- **Speed**: Freedoom MAP01 played (walk.txt) 52.3 frames a second in the
  sandbox over 1050 frames (42.2 in the gate's 700 under more load; 28.7
  under a load of 260), native 33 to 60; the title demo, with its changes
  of level, 46.6 in the sandbox and 59.6 native over 2800 frames. softpipe
  gave 3.0. Reelism 2 natively 13.7 over its start (105 frames).
- **States**, Freedoom MAP01 played, frames 175 to 1050: 71.5 to 72.6 MB,
  saved in 7.3 to 8.6 ms (the fastest of five; the first save of a run
  takes about 19 ms), loaded in 6.1 to 7.2 ms. On softpipe they were 38 to
  48 MB: llvmpipe's own memory (LLVM's code and data for each shader) is
  about 25 MB of every state. Init 8.6 s, the seal 0.17 s.
- **Proved**: the core gate's seven legs (native=sandbox over 700 frames:
  picture, sound, Game State and tic; the sound is there; the controls
  move the player; rerecord; a new host at frame 70; 40 ms of the host's
  time a frame changes nothing; the refusals) and all seven fail with
  GATE_BREAK=all; the frontend gate's seven (the package, Chimera's
  contract tests, chimera-run from a movie, the project in Chimera's
  window headless, the refusal's text, the bindings, nothing written
  outside its folder), of which the four with a deliberate break fail with
  FRONTEND_BREAK=1 (the package, the contract tests and the folder check
  have none: the contract tests are Chimera's own); 2800 frames of the
  title demo native=sandbox.
- **Not proved**: Reelism 2 in the sandbox (below; proved on 2026-12-07); Windows (chimera-run.exe proved on 2026-12-07, below) and macOS; a
  movie made in the window; CI (the workflow is written, never run).

## Reelism 2 on llvmpipe: the cause (2026-12-07)

Reelism 2 crashed in the sandbox at its first change of level when llvmpipe
drew, and not natively (valgrind's memcheck found nothing there); with
softpipe it ran. Every mapping call logged in the guest showed why: LLVM's
code generator asked for a page next to its last one (a bare mmap hint),
and miniBox mapped it where it pointed - over a block musl's malloc had
taken a moment before - then LLVM made it read-only, under the game's
objects. That is machine specification version 2's mmap. The core had
declared version 3, whose hint is kept only where the pages are free, but
`const unsigned int __wbx_machine_spec = 3;` in a C++ file is internal even
inside extern "C" braces: the image held `_ZL18__wbx_machine_spec`, a local
symbol, the host found no `__wbx_machine_spec`, and ran the core as version
2 without a word. So every run until 2026-12-07 was version 2, the
softpipe milestone's too (it has no LLVM, which is why it never met this).

The fix: the symbol declared extern before it is defined (wbx-entry.cpp),
and build-core.sh refuses a core.wbx without the global symbol. The
mremap workaround of 2026-12-06 is gone: it treated the same corruption.
For every core, miniBox's check-wbx.sh now refuses an image that defines
the symbol only locally (a commit in miniBox, with a test that fails
without it).

Measured after the fix, jaffanator01 under load, the core gate's Reelism 2
test (DOOM2.WAD, fight.txt, 350 frames, llvmpipe): native=sandbox at every
35th frame; the state 111.9 MB, saved in 22.4 ms (11.5 the fastest), loaded
in 10.3 ms (10.2); 17.7 frames a second over the 350 frames, which hold the
mod's start and its first change of level. Freedoom MAP01's state at
frame 70 is 70.5 MB.

## The third round (2026-12-07)

- **The OpenGL setting** (owner, 2026-12-07: "if it's cheap"): llvmpipe, the
  default, or softpipe, which draws the same 2D layer at about a tenth of
  the speed, for a mod llvmpipe does not draw right. Mesa's own
  GALLIUM_DRIVER, set by the core before the context is made. It changes the
  picture and the speed only.
- **The game does not quit** (patch 0010): the console's quit and exit, and
  the menu's Quit Game, print that the game keeps running; the menu closes.
  Before, they ended the engine and the machine ran nothing more.
- **Proved**: the core gate has ten tests now. New: "quit" (the menu's
  Quit Game answered Yes at frame 95, tests/quit.txt: both runs print that
  the game keeps running, reach frame 210 and walk the player, native=
  sandbox) and "opengl" (softpipe native=sandbox over 140 frames, 8.0
  frames a second; "swrast" refused with its text). Each of the two fails
  with GATE_BREAK set to its name. All ten pass; the frontend gate's seven
  pass on the same core.wbx (the contract tests read the new setting and
  its texts).

## Windows (2026-12-07)

Windows 11 Home in a KVM VM on jaffanator01, Chimera's Windows build of
chimera-run.exe (the engine without the window: Qt for Windows was not
built), the package the frontend gate tested (its core.wbx is 20299ac6).
The frontend gate's project, 350 frames of Freedoom MAP01 from walk.txt,
run three ways: straight (17 s), with a saved state at every frame (27 s),
and with a rewind loop over frames 300 to 1 (25 s). All three exited 0,
and each one's Game State at frame 350 and its picture at frame 349 are
byte for byte those of the same project run on Linux, which are the native
reference's. Not proved on Windows: the window, sound, Reelism 2.

## The sticks' up and down were the wrong way (2026-12-08, Chimera issue 748)

Chimera issue 748: with a game controller, the left stick pushed up walked
the player back, and the right stick pushed down looked up. Left and right
were right on both sticks.

The cause was in the core's default bindings, not in Chimera. Chimera gives
a stick's up and down as SDL (the library it reads gamepads with) gives
them: negative when the stick is pushed up, and it always has (Chimera's
source/ui/viewmodel/src/gamepads.cpp). The tic command's forward and look
values are the other way: positive walks forward and looks up. The bindings
multiplied the Y axes by +0.4 (Forward Speed) and +0.02 (Look Speed), so up
became backward and down became up. Both multipliers are negative now
(waterbox/gen-declaration.py, default_keybinds.json); left and right, and
how far a stick pushes, are as before.

What this changes for a movie: nothing already recorded. A movie holds the
controls' values (Forward Speed -51, Look Speed 655), not where the stick
was, so a movie made before plays exactly as it did. What changes is the
value a stick records from now on: up now records +51 instead of -51. A
person who flipped the axes by hand in Controller Config keeps the
bindings they chose (Chimera keeps only what differs from the package),
which are now the package's own.

The test: the core gate's new "sticks" test (waterbox/tests/sticks.py)
works out each stick direction's values from the package's bindings the way
Chimera does (a stick up is -10000, down +10000; the binding's dead zone,
multiplier and the control's range), holds it for ten tics in Freedoom
MAP01 in the sandbox, and compares the Game State with a run holding
nothing and a run holding the key for the same direction. Measured on
jaffanator01:

| direction | before the fix | after | its key |
|---|---|---|---|
| left stick up: forward | -32.0 units (backward, into a wall) | 169.4 units | 82.7 units |
| left stick right: strafe right | 79.7 units | 79.7 units | 79.4 units |
| right stick right: turn right | 72.0 degrees | 72.0 degrees | 35.2 degrees |
| right stick down: look down | -36.0 degrees (up) | 36.0 degrees | 24.7 degrees |

Left and right did not change (the same 79.7 units and 72.0 degrees); the
stick turns and walks farther than the key because its full push is larger
than the key's speed. With GATE_BREAK=sticks (every analog binding turned
the other way) all four directions fail. The core gate has eleven tests now
and all pass (Reelism 2's skipped, its files not given); the frontend gate's
seven pass on the new package. The same four directions were also played as
Chimera movies through chimera-run on Doom II MAP01 (DOOM2.WAD, local only):
forward 252.5 units, strafe right 143.9, turn right 72.0 degrees, look down
36.0, each the way of its key. Not proved: a real gamepad in Chimera's
window, and Windows (the reporter's system; the bindings are the same file
there). The test does Chimera's arithmetic itself rather than calling
Chimera's code, so a change to Chimera's convention would not be seen by it.

## The mouse turns and looks, and its wheel changes weapons (user-decided, 2026-12-09, Chimera issue 757)

Chimera issue 757: the mouse did nothing in UZDoom, and pressing the middle
button (Chimera's Capture Mouse) said "Nothing bound to mouse, not capturing
cursor". The package bound turning and looking only to a game controller's
right stick, and Chimera captures the mouse only for a control bound to it.
Decided by the owner (2026-12-09):

- Two new controls, **Mouse Turn** and **Mouse Look**, after the six axes
  there were (so a movie's columns stay where they were). The tic's turn is
  what it would have been without them (Turn Speed, or the turn buttons'
  speed while Turn Speed is 0) plus Mouse Turn, kept in the command's 16
  bits; the same for look. The stick and the keys keep their bindings.
- Bound by default to how far the mouse moves (`RMouse X`, `RMouse Y`) at
  UZDoom's own speed: Mult -0.1171875, dead zone 0. UZDoom at its defaults
  turns a pixel of mouse movement into 2 (m_sensitivity_x) x 1 (m_yaw) x 16
  = 32 of the 65536 a circle has (src/common/engine/d_event.cpp,
  src/d_main.cpp); Chimera pushes a control all the way at 120 pixels in a
  frame, so the multiplier is 32 x 120 / 32768. Right turns right and down
  looks down, as in UZDoom. At 120 pixels in a frame (3840, 21 degrees) a
  frame's movement goes no further, Chimera's limit for every core.
- The wheel, which Chimera can now bind (`WMouse WheelUp`, `WMouse
  WheelDown`, a notch a press of one frame): down takes the next weapon and
  up the previous one, as UZDoom's own bindings do (mwheeldown weapnext,
  mwheelup weapprev in wadsrc/static/engine/commonbinds.txt). Needs a Chimera
  with the wheel; an older one never sends those names, and its contract
  tests refuse them.

Not like UZDoom's mouse: UZDoom scales a mouse turn by the weapon's
FOVScale and LookScale (a zoomed weapon turns slower); the tic command here
is written as it is, as Turn Speed always was.

The tests, measured on jaffanator01 (software GL, no real card):

- The core gate's new "mouse" test (waterbox/tests/mouse.py) works out the
  controls' values the way Chimera does for the mouse moved 10 pixels a
  frame (how far it moved, the binding's dead zone, multiplier and the
  control's range: -320 a frame), holds it for ten tics of Freedoom MAP01
  in the sandbox, and compares the Game State with a run holding nothing.
  Moved right, the player turns 17.578 degrees right; moved down, it looks
  17.578 degrees down; both are what UZDoom's own mouse turns for 100
  pixels (3200 of 65536). The mouse and the right stick held together turn
  89.594 degrees, the two runs' 72.016 and 17.578 added. With
  GATE_BREAK=mouse (the mouse's bindings turned the other way) the first
  two fail (-17.578 degrees each); the third still passes, as it should,
  since it checks that the two add up whichever way the mouse goes.
- The frontend gate's new "engine:old-movie" test plays, through
  chimera-run, a movie whose LogKey (the movie's list of its columns) has
  no Mouse Turn or Mouse Look: 53 names, so every button's column sits two
  places before where the core now has it. Chimera reads a movie's lines by
  the LogKey's names, so the 350 frames play to the native reference's
  Game State. With FRONTEND_BREAK=1 the movie's LogKey names the new
  controls but its lines are the old ones, and the test fails.
- A project made before, in Chimera's window with the published nightly
  package (99756a9), the mouse bound by hand to Turn Speed and Look Speed
  and moved as below: 420 frames, its movie with no mouse columns. Played by
  chimera-run on the nightly, on this core before the change (8cdbc5c) and
  on this one, it reached the same Game State on all three (the player
  turned 86.13 degrees right and looked 21.09 degrees down).
- In Chimera's window under Xvfb (an X server with no screen), with this
  package and its default bindings: the middle button over the picture
  captured the mouse, the mouse moved 490 pixels right and 120 down through
  the X server's test extension, and the movie recorded Mouse Turn adding
  to -15680 and Mouse Look to -3840 (32 a pixel, as UZDoom): the player
  turned 86.13 degrees right and looked 21.09 degrees down. The wheel
  turned three notches down pressed Next Weapon on three frames (193, 196,
  199), each alone. chimera-run replaying the saved project reached the
  same Game State as the window.
- The core gate passes whole: 11 tests pass, the new one among them, and
  Reelism 2's is skipped (its files not given). The frontend gate's 8 pass,
  the new one among them, with Chimera's commit 149cf78f (the wheel
  bindable); before it, Chimera's contract tests refuse the wheel's names.

Not proved: a real mouse, Windows and macOS; a real graphics card; a
zoomed weapon (see above); Doom II itself (only Freedoom was played).

## Saved games: Export Save Data and the Saved games slot (2026-12-10, Chimera issue 790)

Chimera issue 790: the core had no Export Save Data (in Chimera's Game
menu, which is the Emulator menu's name while a game core runs), so a game
saved from UZDoom's menu could not leave the project.

**What is save data here.** UZDoom writes its saved games as `.zds` files
(a zip of the level's state) in its save folder, named by
`G_BuildSaveName`: the menu's saves, quicksaves and autosaves, and a mod's.
In the core every file the game writes is a file in the machine's own
memory (`platform/chimera_seams.c`), so these saves are already in every
savestate and rewind with it. What was missing is taking them out of the
project and putting them into another one. The configuration file the game
writes is not save data: the core never reads it back (settings come from
the project). Chimera's docs/save-data.md says a core whose saves live
inside the machine still exports them (2026-08-28), so this core does.

**What changed.**

- Export Save Data is miniBox's ready-made window (`waterbox_windows.h`,
  added by `add-windows.py` in `build-package.sh`). It writes a zip of every
  `.zds` file the game has written, each under its own name without the
  folder, for example `save0.zds`.
- The save data exports (`GetSaveDataFileCount`, `...Name`, `...Size`,
  `...Buffer`, in `wbx-entry.cpp`) list them. Listing changes nothing in the
  machine.
- A new slot, Saved games (`savedata`, any number of `.zds` files), gives
  them back. Each one is put in the game's save folder before the machine is
  sealed, as if the game had written it, so Load Game lists it. A zip of
  them, as the window writes it, goes in the same slot: Chimera opens a zip
  given to a slot whose id starts with "save".
- A file in that slot that is not a saved game (not named `.zds`, or not a
  zip inside) stops the project from starting, with the text
  `error.not_a_save` naming it, instead of being ignored. The new texts are
  in all 26 languages.

**Tests.** `tests/save.txt` saves a game from the menu on Freedoom MAP01
after a walk forward (Menu, Up twice to Save Game, Enter, Enter on a new
slot, Yes typed as its name, Enter); `tests/load.txt` loads it (Menu, Down
twice to Load Game, Enter, Enter). The runners' `--savedata-out DIR` writes
what Export Save Data exports.

- `savedata` (test script): the save is exported as `save00.zds` (28285
  bytes), the same bytes from the native reference and the sandbox. Given
  back in the Saved games slot of a new run, it is exported again as given,
  and Load Game puts the player where it was saved (x 524.8, y -192, z -64,
  angle 0, health 100), not where a fresh start puts him (x -192).
- `savedata:refusal` (test script): a file in the slot that is not a saved
  game stops the machine with `error.not_a_save`.
- `engine:savedata` (frontend test): the saving movie played by
  `chimera-run --export-savedata` exports the reference's bytes; zipped as
  the window zips it and given to a new project's Saved games slot (which
  Chimera opens), it is exported again as given, and the loading movie puts
  the player where it was saved.

Results on jaffanator01 (chimera-dev): the core's test script 13 ok, 1 skipped
(Reelism 2's files not given); the frontend test script 9 ok, the contract tests
among them, which first caught five translations that bent the name
UZDoom ("UZDooms", "UZDoomin"), now written around it.
Broken on purpose (GATE_BREAK=savedata, FRONTEND_BREAK=1), each failed: the
run given the save but not the input that loads it stays at the start
(`savedata`, `engine:savedata`), and a real saved game in the slot is not
refused (`savedata:refusal`). Through miniBox's window (the engine's
request, as Chimera's interface makes it), after the saving movie, the zip
holds `save00.zds` stored as it is, the bytes `chimera-run
--export-savedata` wrote.

Not proved: Doom II itself and mods (only Freedoom was played); the window
in Chimera's own interface (its request was made through the engine, as
the interface makes it); Windows and macOS.

## The same saved game on every computer (2026-12-11)

From the commit above, the saved games test failed on GitHub's runner and
passed on jaffanator01. On the runner the native reference and the sandbox
wrote the player's fields into the saved game in another order
(`map01.map.json`, 129449 bytes in both, the first difference at byte
19602: `HexenArmor` against `RunHealth`).

**The cause.** UZDoom writes an object's script fields by walking a hash
table keyed by name (`PSymbolTable::WriteFields`,
`src/common/scripting/core/symbols.cpp:378`). A name's key is its number in
UZDoom's table of names, and names are numbered in the order they are first
made (`src/utility/name.cpp:135`). When no language is set, UZDoom takes
one from the host's LC_ALL, LC_MESSAGES or LANG
(`FStringTable::GetSystemLocale`, `src/common/engine/stringtable.cpp:50`).
This happens at startup, before the game's scripts are compiled
(`d_main.cpp:3777`). A language that UZDoom has no texts for adds names to
the table, so every name made after it gets another number, and the walk
visits the fields in another order. The settings in a saved game
(`C_SerializeCVars`) and a script's Map are written the same way. The
sandbox gives the core no environment variables at all, so it gets English
(en-US) on every computer. GitHub's runner sets LANG=C.UTF-8 and the
native reference read it. chimera-dev on jaffanator01 sets no LANG, so
there both builds agreed.

The builds were not the cause. CI and chimera-dev both compile with GCC
13.3.0 and build the same libraries. Only the runner's CMake is newer, and
it finds fewer system packages, none of which the core uses.

Reproduced on jaffanator01: the unchanged test script fails with
LANG=C.UTF-8, with the runner's own message (byte 19602, `HexenArmor`
against `RunHealth`), and passes without it.

**The fix.** run-native clears its environment before the engine starts,
keeping only TZ=UTC. The sandbox runs the core the same way. The package
does not change: its saved games and savestates are written as before.
Both test scripts now run with LANG=C.UTF-8 on every computer, so a host
variable that reaches the reference fails the saved games test on
jaffanator01 too, not only on the runner.

**Checked**, on jaffanator01 (chimera-dev), Freedoom MAP01, a game saved
from the menu at frame 300, under four host environments: none, none
again, the runner's (LANG=C.UTF-8) and a German one (LC_ALL and LANG
de_DE.UTF-8, TZ Asia/Tokyo, another HOME, FREETYPE_PROPERTIES):

- the sandbox's saved game is the same bytes under all four;
- the old reference's differed under the runner's and the German one, and
  under the German one its pictures differed from frame 200 (the menu's
  texts in German);
- the fixed reference's saved game is the same bytes under all four.

**Savestates.** Only the sandbox makes them, and they hold the same table
of names on every computer, because the core sees no host environment
variables. But two savestates of the same run differ in one byte, even on
the same computer. UZDoom asks the processor what it is at startup
(`CheckCPUID`, `d_main.cpp:3794`) and keeps the answers in the machine's
memory: the maker, the name (on jaffanator01 "AMD Eng Sample:
100-000001245-08") and, in the byte that differs, the number of the
processor core the run happened to be on (`CPUInfo::APICID`). A savestate made on another processor differs
in more bytes. The game played the same in every run here (the picture,
the sound and the Game State at frames 100, 200 and 300). Making those
answers the same on every computer was not done here; it is done on
2026-12-12 (below).

**Not changed.** The order still follows the numbering of names. A
project with other files (a mod) numbers its names otherwise and writes
its fields in another order, the same in both builds and on every
computer. A saved game also names the build that wrote it ("Software" in
`info.json` and in the picture: UZDoom's version, the core's commit, and
"-m" when the checkout had changes), the same for both builds of one
checkout.

## Chimera's turbo states check (2026-12-11)

Chimera's Turbo seek runs frames without drawing them
(`SetRenderingEnabled(0)`) and stores states on the way; each must be the
same bytes as a state stored after the same frames drawn, or TAStudio's
state history check reports them as bad (the owner decided on 2026-12-10
that every core's test script checks this). This core draws every frame
whatever the switch says (`g_render` is `ECL_INVISIBLE` and nothing reads
it; the picture is OSMesa's buffer), so it passes as it is.
`waterbox/tests/run-frontend.sh` runs the check as `engine:turbo-states`
(`chimera-run --check-turbo-states 100,200,350` on the Freedoom MAP01
movie's project), and CI asks for it by name. It runs on Mesa's llvmpipe,
as everything in this core does.

## The same processor on every computer (owner, 2026-12-12)

UZDoom asks the processor what it is when it starts (`CheckCPUID`,
`src/common/utility/x86.cpp`, called from `d_main.cpp`) and keeps the
answers in a global struct, `CPU` (`CPUInfo`, 112 bytes). In the sandbox the
CPUID instruction runs on the real processor, so the struct held the host's
maker, its name, its feature bits and the number of the processor core the
game started on (the APIC id). The struct's page is in every savestate, so
the same movie stored different states on different computers, and even on
different cores of one computer.

**Decided by the owner:** fix it in UZDoom. Patch 0011 makes `CheckCPUID`
report one fixed processor when built as the core (`CHIMERA_CORE`): maker
"Chimera", name "x86-64 with SSE2, the same on every computer", family,
model and stepping 0, the feature bits every x86-64 has (FPU, TSC, CX8,
CMOV, CLFLUSH, MMX, FXSR, SSE, SSE2; no SSE3, no AVX), 64-byte cache lines,
processor core 0. It no longer runs CPUID at all.

**What reads the struct.** Every reader in UZDoom, from a search of the
source:

- `d_main.cpp` prints it at startup (`DumpCPUInfo`). The console's text now
  says "CPU Vendor ID: Chimera ... Features: SSE2" on every computer.
- `DCanvas::Resize` (`src/common/rendering/v_video.cpp`) pads a canvas wider
  than 640 pixels by the cache line size. The core's pictures are 320 or 640
  wide, so this is not reached for them. For a wider canvas the pad is 64
  bytes, which is what every x86-64 reports anyway.
- `stats.h` reads `bRDTSC` only in its 32-bit x86 code, which is not built.
  The 64-bit timing code reads the time stamp counter only when
  `PerfAvailable` is set, and the core's `CalculateCPUSpeed` clears it.
- `d_anonstats.cpp` (the statistics sender) is not built (`NO_SEND_STATS`).

None of them picks a code path, so the game plays the same and as fast.
UZDoom's drawing code chooses SSE2 at compile time, not from this struct.
On aarch64 upstream's `CheckCPUID` already asks nothing: it fills zeros and a
cache line size fixed when the core is compiled. The patch leaves that alone
(the core has no aarch64 build yet).

**Other code in the core that asks the processor.** Every CPUID instruction
in `core.wbx` (from `objdump`), and what each one does:

- Mesa's `_util_cpu_detect_once`: asks, then its answers are replaced by
  one fixed CPU (mesa-patches/0001, 2026-12-06). LLVM's
  `getHostCPUName` and `getHostCPUFeatures` are in the image, but on x86-64
  Mesa calls neither: the CPU name is the fixed "x86-64" (the same patch),
  and the features come from Mesa's fixed answer.
- simdutf (`src/utility/simdutf`, UZDoom's text conversion): picks an
  implementation for this processor (AVX-512, AVX2, SSE4.2 or plain C) the
  first time it is used and keeps a pointer to it in the same page as `CPU`.
  It is used only for text in a TrueType font (`FFont::CanPrint`,
  `StringWidth`, `ConvertStringToUTF32`). In 140 frames of Freedoom it was
  never used: the pointer is still 0 in the state. A mod or language that
  draws a TrueType font would store a host-dependent pointer in its states.
  Not fixed in that round. Fixed on 2026-12-13 by patch 0012: see "One
  text converter on every computer", below.
- LZMA's `CPU_IsSupported_*`: used only by the compressor and SHA-256, which
  UZDoom does not call. Its CRC is chosen without asking on x86-64.
- libwebp's `x86CPUInfo`: only SSE2 code is built (no -msse4.1), and SSE2 is
  on every x86-64. Its page was not in the state.
- DUMB's resampler (module music) asks only for SSE: on every x86-64.
- LLVM's BLAKE3 hash (`get_cpu_features`): its page was not in the state.
- libstdc++'s `std::random_device`: in the image, but UZDoom's own source
  does not use it (abseil's code was not searched).
- Not CPUID, but close: abseil reads the processor's time stamp counter in
  its clock and mutex code. Whether the core ever reaches that code was not
  checked.

**Tests.** A new core test, `cpuid` in `waterbox/run-gate.sh`: the same 140
frames of Freedoom MAP01 (`tests/walk.txt`) run twice in the sandbox, pinned
to the first and the last processor core the test may use (`taskset`), and a
state is stored at frame 140. The two states must be the same bytes, and the
struct in them (`waterbox/tests/cpu-fields.py`, which finds the page of the
symbol `CPU` in the state) must be the fixed answer. CI asks for it by name.

Measured on jaffanator01 (chimera-dev; one AMD computer, "AMD Eng Sample:
100-000001245-08", family 26):

- Before the fix (the same checkout without patch 0011): the two states,
  71260749 bytes each, differ in exactly one byte, `CPU+0x4b`, the APIC id:
  0 on processor core 0, 223 on core 255. The struct in both: maker
  "AuthenticAMD", name "AMD Eng Sample: 100-000001245-08", leaf 1 EDX
  178bfbff, leaf 7 f1bb97ab,18415fde,10000110. The test fails.
- After: the two states, 73329229 bytes each, are the same bytes; the struct
  in both is the fixed one (maker "Chimera", leaf 1 EDX 07888111, leaf 7
  zero, APIC id 0). The test passes.
- With `GATE_BREAK=cpuid` (the second run's input one frame late) the test
  fails, as it should.
- The game is the same: the picture, the sound, the Game State and the tic
  agree at every 35th frame for 1050 frames, before against after. 31.2
  frames a second before and 32.1 after, run side by side.
- State sizes moved with the build: 71.3 to 72.6 MB at frames 175 to 1050
  before, 71.3 to 76.7 MB after, larger at some frames and smaller at
  others. The difference is in the heap (the game's memory from malloc), whose
  layout differs between the two builds; the printed CPU text is one
  allocation that changed size. That this is the whole cause was not shown.
- The core test script: 14 ok, 1 skipped (Reelism 2, its files not given).
  The frontend test script: 10 ok, Chimera's contract tests among them.
  Chimera's `test-packages` on the package: 0 failed. Chimera was the shared
  build at commit 99aae0d5.

**Not proved.** Only one computer was used. A second processor was tried
twice, and neither could run the sandbox: qemu-user (as a Haswell and as a
Nehalem) and valgrind each give the program their own CPUID answers, but
neither offers the FSGSBASE instructions, so miniBox ran with its "%fs swap
off" and the core crashed while starting. So an Intel computer's states were
not compared with these. What differs on one computer between processor
cores is gone. Something else that varies only between processor models
would not have been seen (the list above is what could).

## One text converter on every computer (2026-12-13)

UZDoom converts the text it draws in a TrueType font from UTF-8 to UTF-32
with simdutf (`src/utility/simdutf`, version 7.7.0). For x86-64 simdutf
carries four converters: one for AVX-512 (simdutf calls it "icelake"), one
for AVX2 ("haswell"), one for SSE4.2 ("westmere") and one in plain C
("fallback"). The first time it converts, it asks the processor (CPUID)
which of them it can run and keeps a pointer to the best in the machine's
memory, so a state stored while a mod or a language draws a TrueType font
would hold the computer's choice. The section above found this and left it.

**The fix.** Patch 0012 builds simdutf with
`SIMDUTF_IMPLEMENTATION_ICELAKE`, `_HASWELL` and `_WESTMERE` set to 0, in
the core's build only (`CHIMERA_CORE`, which the native reference build
has too). With one converter left, simdutf takes its own "single
implementation" path, chosen when it is compiled: every conversion calls
the plain C converter, and the code that picks one at run time is never
called. That code (`available_implementation_list::detect_best_supported`
and `implementation::supported_by_runtime_system`, 4 CPUID instructions)
is still compiled into the core; nothing calls it in this path, and
UZDoom's own code calls neither (searched). The test below shows no CPUID
runs after the start.

What is in the built core (`nm` on `core.wbx`):

- Before (b54d19a): 110 symbols of the AVX-512 converter, 119 of the AVX2
  one, 115 of the SSE4.2 one, 88 of the plain C one.
- After: 0, 0, 0 and 88. The native reference (`run-native`) has 0 of the
  AVX2 one too.

**A way to make the processor answer otherwise.** `run-wbx` has a new
option, `--cpuid-as sse2|avx2|host`. It turns on Linux's CPUID faulting
(`arch_prctl(ARCH_SET_CPUID)`, on a processor with the `cpuid_fault` flag),
so that every CPUID instruction stops the program, and answers each one
itself: as this processor with SSE2 and nothing newer (sse2), without
AVX-512 (avx2), or as it is (host). Only the machine's own CPUIDs are
changed. It prints how many the machine ran before it was sealed (its
start) and after. Where faulting is not offered it prints `cpuid-as:
unavailable` and stops.

**The test content.** A small mod written for this repository,
`waterbox/tests/ttf-text`: every frame it draws one line in Hack, a
TrueType font that UZDoom carries (`fonts/dynamic` in `uzdoom.pk3`), with
letters outside ASCII (German umlauts, sharp s and the euro sign). In its
states the plain C converter has been made (its guard is set and its
vtable is in place); in 140 frames of Freedoom without the mod it never
is. So the mod makes the conversion run.

**Tests.** Two new legs in `waterbox/run-gate.sh`:

- `ttf-text`: the mod for 140 frames; native and sandbox agree; the
  picture at frame 140 is not that of Freedoom alone (the line is drawn);
  `core.wbx` holds no simdutf converter but the plain C one. CI asks for
  it by name.
- `ttf-cpuid`: the mod for 140 frames three times, with `--cpuid-as sse2`,
  `avx2` and `host`, and a state stored at frame 140. The three states
  must be the same bytes, and the machine may run no CPUID after its
  start. It SKIPs where CPUID faulting is not offered; CI does not ask for
  it by name, as whether GitHub's runners offer it was not checked.

Measured on jaffanator01 (chimera-dev; one AMD computer, "AMD Eng Sample:
100-000001245-08", family 26, which has `cpuid_fault`):

- Before (b54d19a's build, package sha1
  c7e376d9a6e6cda1c556f98aa55b0db82fddc3a7), the mod's 140 frames with the
  new `run-wbx`: the machine ran CPUID 8 times before it was sealed
  (Mesa's `_util_cpu_detect_once`, whose answers mesa-patches/0001
  replaces with fixed ones) and after it 1 time as sse2, 2 times as avx2
  and 2 times as host: simdutf's. The states, 79346309 bytes each, differ in 2 bytes, at
  simdutf's `active_implementation`: a pointer to the plain C converter
  (sse2), to the AVX2 one (avx2) and to the AVX-512 one (host). The
  picture, the sound and the Game State at frame 140 were the same in all
  three.
- After: the three states are the same 75712977 bytes; the machine ran
  CPUID 8 times before it was sealed and 0 after, in each. The pointer
  `active_implementation` is 0 in all three: never used.
- Each leg fails when it should. In a copy of the gate with only these
  two legs: the core from before fails both (ttf-text: 344 symbols of the
  other converters; ttf-cpuid: the states differ, and CPUID ran 1, 2 and 2
  times after the start). `GATE_BREAK=ttf-text` (the sandbox's input one
  frame late) fails ttf-text from frame 70; `GATE_BREAK=ttf-cpuid` (the
  third run's input one frame late) fails ttf-cpuid. The other leg passed
  each time.
- The core test script: 16 ok, 0 failed, 1 skipped (Reelism 2, its files
  not given), in 549 s; cpuid, ttf-text and ttf-cpuid among the passed.
  The frontend test script: 10 ok, 0 failed, Chimera's contract tests
  among them. Chimera's `test-packages` on the package alone: 0 failed.
  The package's sha1 is 6d8959732b5432c6814546fbee53ad71b31699c2. Chimera
  was the shared build at commit 414da0c9.

**Not proved.** Only one computer was used: the other processors' answers
were made by `run-wbx` on this one, not seen on an Intel computer or an
older one. Whether GitHub's runners can make CPUID trap was not checked
(the leg SKIPs there if not). The mod draws one line in one font; UZDoom's
other uses of simdutf (`FFont::CanPrint`, `StringWidth`) go through the
same converter, but were not exercised on their own.

## Next

1. Windows: the same in Chimera's window, once Qt for Windows is built.
2. Mesa's guest build with -mno-tls-direct-seg-refs (an Intel Mac), and
   an aarch64 package.
3. A mod's own network events as controls (DEM_NETEVENT), per mod.
