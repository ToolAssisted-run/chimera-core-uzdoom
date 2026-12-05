# Building chimera-core-uzdoom

First milestone: the native reference and the sandboxed core, run by the
harnesses. There is no package yet.

## Requirements

Ubuntu 24.04 (what Chimera's CI uses), with gcc and g++ 13, cmake 3.28,
ninja, meson, python3 with mako and packaging (or python3-venv: setup-mesa.sh
makes its own), and curl. A checkout of Chimera with its submodules, for
miniBox:

    git clone --recurse-submodules https://github.com/ToolAssisted-run/chimera.git
    mb=$PWD/chimera/extern/chimera-common-minibox
    meson setup "$mb/build/meson-linux" "$mb" && meson compile -C "$mb/build/meson-linux"
    meson setup "$mb/build/meson-cpp" "$mb" -Dguest_cpp=true && meson compile -C "$mb/build/meson-cpp"

## Sources

    git clone https://github.com/ToolAssisted-run/chimera-core-uzdoom.git
    cd chimera-core-uzdoom
    git submodule update --init --depth 1

`extern/uzdoom` is UZDoom at the pinned commit. It is never built in or
edited: `waterbox/build-core.sh` copies it to `build/uzdoom-src` and applies
`patches/` there, all of them or none.

## Steps

    waterbox/setup-mesa.sh -n                 # Mesa for the native reference
    waterbox/setup-mesa.sh -m "$mb"           # Mesa for the guest
    waterbox/build-core.sh native -m "$mb" -j 16
    waterbox/build-core.sh guest -m "$mb" -j 16

The native build comes first: the guest build runs its lemon and re2c. The
native build also writes the engine's data, `build/native/data/uzdoom.pk3`
and `game_support.pk3` (built with BUILD_NONFREE off).

Outputs: `build/native/run-native`, `build/guest/core.wbx` (checked by
miniBox's check-wbx.sh) and `build/guest/run-wbx`.

## Running

A work dir holds what the machine is given, each file under its own name:
`uzdoom.pk3`, `game_support.pk3`, the IWAD, any mods, and
`uzdoom-args.txt`, UZDoom's command line, one argument a line, for example:

    -iwad
    freedoom2.wad
    -width
    320
    -height
    200
    -nosound
    +vid_rendermode
    0
    +cl_capfps
    1
    +map
    MAP01

Then:

    build/native/run-native <workdir> --frames 700 --input waterbox/tests/walk.txt
    build/guest/run-wbx build/guest/core.wbx <workdir> --frames 700 --input waterbox/tests/walk.txt \
        --measure-every 175

Both print a digest line every 35 frames (`frame`, the game's tic, the lag
frames so far, the picture's hash), which must agree line for line.
`run-wbx --measure-every K` prints a state's size and the time to save and
load it every K frames; `--rerecord` saves and loads before every frame;
`--session-at N` moves the machine to a new host at frame N.
`UZ_PROFILE=<file> run-native ...` samples the frames, and
`tools/profile-report.py build/native/run-native <file>` names where the
time went.
