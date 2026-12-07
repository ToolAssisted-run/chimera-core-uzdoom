# AGENTS.md - chimera-core-uzdoom

UZDoom as a Chimera core: one thread, one tic a frame, the picture drawn by
Mesa's llvmpipe compiled into the core, the core's own sound mixer, the
controls as the tic command.
Read `docs/PLAN.md` (decisions, measurements) before changing anything, and
Chimera's `AGENTS.md` and `docs/new-core.md` for the rules every core keeps.

## Layout

- `extern/uzdoom` - upstream, a pinned submodule. Never edited.
- `patches/` - numbered, applied all together by `waterbox/build-core.sh`
  to a copy in `build/uzdoom-src`. Each is a build option or a hook, guarded
  by `CHIMERA_CORE`. Regenerate the series from a git checkout of upstream
  with one commit per patch (`git format-patch`), never by diffing a tree
  two patches touch.
- `waterbox/platform/` - UZDoom's platform layer for the core, in place of
  `src/common/platform/posix/sdl`: video (OSMesa), input (the menu's keys),
  sound (the mixer), system (no host paths), seams (wrapped C library calls:
  the clock, rand, the files the game writes, threads, mremap), the project's
  settings and slots (chimera_wbx.c), LLVM's dynamic loader (jit-symbols.c).
- `waterbox/gen-declaration.py`, `waterbox/texts.py` - the declarations and
  every text in every language Chimera has.
- `waterbox/uzdoom-driver.cpp` - the engine on its own stack, one frame at a
  time; the clock; the controls.
- `waterbox/wbx-entry.cpp` - the guest ABI.
- `waterbox/run-native.cpp`, `waterbox/run-wbx.c`, `waterbox/harness.h` -
  the native reference and the sandbox runner; same schedule, same digests.
- `waterbox/setup-mesa.sh`, `waterbox/build-core.sh`,
  `waterbox/guest-toolchain.cmake` - the builds.
- `tools/profile-report.py` - names where `UZ_PROFILE` samples fell.

## Commands, in order

    mb=<chimera>/extern/chimera-common-minibox     # built: meson-linux and meson-cpp
    waterbox/build-llvm.sh native && waterbox/build-llvm.sh guest -m "$mb"
    waterbox/setup-mesa.sh -n && waterbox/setup-mesa.sh -m "$mb"
    waterbox/build-core.sh native -m "$mb" -j 16
    waterbox/build-core.sh guest -m "$mb" -j 16
    build/native/run-native <workdir> --frames N [--input FILE]
    build/guest/run-wbx build/guest/core.wbx <workdir> --frames N [--input FILE] [--measure-every K]
    waterbox/run-gate.sh
    waterbox/tests/run-frontend.sh --chimera-root <chimera>
    python3 waterbox/gen-declaration.py    # after changing the controls, settings or texts

A work dir is in `docs/BUILDING.md`. Native and sandbox digests must agree.

## Rules

- One thread: `pthread_create` aborts the machine by design.
- No host clock, no host files, no network: the clock is the driver's, the
  files are the mounted names, and the socket code is compiled out.
- Every frame is drawn, turbo too.
- No commercial game, firmware or mod with unclear terms is committed or
  given to CI. Test content that may not be distributed stays outside the
  repository.
- Commits: `SergioMartin86 <eienburuu@gmail.com>`, no trailers, explicit
  paths, one tested round per commit, with what ran and the numbers.
