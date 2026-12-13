# Building chimera-core-uzdoom

The native reference, the sandboxed core, the package and the gates.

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

    waterbox/build-llvm.sh native -j 16       # LLVM 18.1.8 for llvmpipe
    waterbox/build-llvm.sh guest -m "$mb" -j 16
    waterbox/setup-mesa.sh -n -j 16           # Mesa for the native reference
    waterbox/setup-mesa.sh -m "$mb" -j 16     # Mesa for the guest
    waterbox/build-core.sh native -m "$mb" -j 16
    waterbox/build-core.sh guest -m "$mb" -j 16
    waterbox/build-package.sh -r <chimera checkout>   # into <chimera>/build/Cores

The native build comes first: the guest build runs its lemon and re2c. The
native build also writes the engine's data, `build/native/data/uzdoom.pk3`
and `game_support.pk3` (built with BUILD_NONFREE off). The declarations are
written by `waterbox/gen-declaration.py` (from the driver's tables and
`waterbox/texts.py`); `build-package.sh` refuses them when they are out of
date.

Outputs: `build/native/run-native`, `build/guest/core.wbx` (checked by
miniBox's check-wbx.sh), `build/guest/run-wbx` and `uzdoom.chimeraCore`.

## The gates

    waterbox/run-gate.sh                                   # native against sandbox
    waterbox/tests/run-frontend.sh --chimera-root <chimera>  # the package in Chimera

Both fetch Freedoom 0.13.0 (`waterbox/tests/fetch-freedoom.sh`). The gate's
Reelism 2 leg runs when `REELISM2_PK3` and `DOOM2_WAD` name the files, and
SKIPs otherwise. Its `ttf-cpuid` leg SKIPs on a computer that cannot make
CPUID trap (see `--cpuid-as` below). `GATE_BREAK=all` and `FRONTEND_BREAK=1`
break every leg on purpose, to see each fail.

## Running

A work dir holds what Chimera would mount: `uzdoom.pk3`,
`game_support.pk3`, the IWAD, any mods, and the project's `slots` and
`settings` files, for example `{"iwad": ["freedoom2.wad"], "files": []}` and
`{"startMap": "MAP01", "skill": "4"}`.

Then:

    build/native/run-native <workdir> --frames 700 --input waterbox/tests/walk.txt
    build/guest/run-wbx build/guest/core.wbx <workdir> --frames 700 --input waterbox/tests/walk.txt \
        --measure-every 175

Both print a digest line every 35 frames (`frame`, the game's tic, the lag
frames so far, the picture's hash), which must agree line for line.
`run-wbx --measure-every K` prints a state's size and the time to save and
load it every K frames; `--rerecord` saves and loads before every frame;
`--session-at N` moves the machine to a new host at frame N;
`--cpuid-as sse2|avx2|host` makes the processor answer the machine's CPUID
instructions as one with SSE2 only, as one with AVX2 and no AVX-512, or as
itself, and counts them (Linux only, on a processor that can make CPUID trap:
the `cpuid_fault` flag in `/proc/cpuinfo`).
`UZ_PROFILE=<file> run-native ...` samples the frames, and
`tools/profile-report.py build/native/run-native <file>` names where the
time went.
