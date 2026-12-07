#!/usr/bin/env bash
# Builds UZDoom and the core, for the native reference or for the sandbox:
#
#   build-core.sh native -m <miniBox>   build/native/run-native, and the
#                                       engine's data (uzdoom.pk3,
#                                       game_support.pk3) in build/native/data
#   build-core.sh guest  -m <miniBox>   build/guest/core.wbx and build/guest/run-wbx
#
# extern/uzdoom is never built in and never edited: it is copied once to
# build/uzdoom-src and patches/ are applied there (all of them or none). The
# engine is built by its own CMake with CHIMERA_CORE on (patch 0001): a static
# library whose platform layer is waterbox/platform, linked here with the
# core's driver, Mesa (setup-mesa.sh) and, for the guest, miniBox's kit. The
# guest build needs the native one first: its lemon and re2c run on the host.
# A guest's configure checks compile but cannot link, so a function check
# answers yes for what musl lacks: stricmp, strnicmp and itoa are said absent.
#
# Usage: ./build-core.sh native|guest -m <miniBox checkout> [-j N]
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
flavour="${1:-}"
shift || true
minibox="${MINIBOX_DIR:-}"
jobs=16
while getopts "m:j:" opt; do
	case "$opt" in
		m) minibox="$OPTARG" ;;
		j) jobs="$OPTARG" ;;
		*) exit 2 ;;
	esac
done
case "$flavour" in native | guest) ;; *) echo "usage: $0 native|guest -m <miniBox> [-j N]" >&2; exit 2 ;; esac
[ -n "$minibox" ] || { echo "build-core: pass -m <miniBox checkout>" >&2; exit 2; }
minibox="$(cd "$minibox" && pwd)"

upstream="$root/extern/uzdoom"
[ -f "$upstream/src/d_main.cpp" ] || { echo "build-core: extern/uzdoom is empty (git submodule update --init)" >&2; exit 1; }
top="$(git -C "$upstream" rev-parse --show-toplevel 2>/dev/null || true)"
[ "$top" = "$upstream" ] || { echo "build-core: extern/uzdoom is not its own checkout ($top)" >&2; exit 1; }

# ---- the patched copy ----
src="$root/build/uzdoom-src"
stamp="$src/.chimera-source"
want="$(git -C "$upstream" rev-parse HEAD) $(find "$root/patches" -maxdepth 1 -name '*.patch' | sort | xargs -r cat | sha1sum | cut -c1-40)"
if [ ! -f "$stamp" ] || [ "$(cat "$stamp")" != "$want" ]; then
	rm -rf "$src"
	mkdir -p "$src"
	git -C "$upstream" archive HEAD | tar -x -C "$src"
	for p in "$root"/patches/*.patch; do
		[ -f "$p" ] || continue
		echo "build-core: applying $(basename "$p")"
		patch -d "$src" -p1 --quiet --no-backup-if-mismatch < "$p"
	done
	echo "$want" > "$stamp"
fi

mesa="$root/build/mesa"
[ -f "$mesa/include/GL/osmesa.h" ] || { echo "build-core: no Mesa (run setup-mesa.sh)" >&2; exit 1; }
plat="$here/platform"
plat_srcs="$plat/chimera_video.cpp;$plat/chimera_input.cpp;$plat/chimera_system.cpp;$plat/chimera_sound.cpp;$plat/chimera_osmesa.c;$plat/chimera_wbx.c;$here/uzdoom-driver.cpp;$here/coroutine.c"
# Nothing of the host's: no SDL, no sound device, no curl, no GTK, no
# system copies of the libraries UZDoom carries.
cmake_common=(
	-G Ninja -DCMAKE_BUILD_TYPE=Release
	-DCHIMERA_CORE=ON "-DCHIMERA_PLATFORM_DIR=$plat" "-DCHIMERA_PLATFORM_SOURCES=$plat_srcs"
	-DBUILD_NONFREE=OFF -DFORCE_INTERNAL_BZIP2=ON
	-DCMAKE_DISABLE_FIND_PACKAGE_SDL2=ON -DCMAKE_DISABLE_FIND_PACKAGE_OpenAL=ON
	-DCMAKE_DISABLE_FIND_PACKAGE_CURL=ON -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON
	-DCMAKE_DISABLE_FIND_PACKAGE_Backtrace=ON -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON
	-DCMAKE_DISABLE_FIND_PACKAGE_Git=ON -DCMAKE_DISABLE_FIND_PACKAGE_ALSA=ON
	-DCMAKE_DISABLE_FIND_PACKAGE_SndFile=ON -DCMAKE_DISABLE_FIND_PACKAGE_MPG123=ON -DCMAKE_DISABLE_FIND_PACKAGE_FluidSynth=ON
	-DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON
	-DFT_DISABLE_ZLIB=ON -DSKIP_INSTALL_ALL=ON
)
# Mesa's headers for the platform layer's OSMesa file. Given through the
# environment, which CMake adds to the toolchain's flags: a CMAKE_C_FLAGS on
# the command line would replace the guest toolchain's (its musl specs).
# ESFMu's x86-64 inline assembly (ZMusic's OPL3 emulator) asks for register
# constraints the large code model cannot meet; its C does the same work.
# miniBox's guest kit headers read the project's settings and slots
# (platform/chimera_wbx.c), in both builds.
extra="-I$mesa/include -I$minibox/source/guest/include -I$minibox/extern/jsmn -D_ESFMU_DISABLE_ASM_OPTIMIZATIONS"
export CFLAGS="$extra" CXXFLAGS="$extra"
# CMake reads them on a build tree's first configure only: a tree made with
# other ones is made again
fresh_tree() {
	if [ -f "$1/CMakeCache.txt" ] && [ "$(cat "$1/.chimera-flags" 2>/dev/null)" != "$extra" ]; then rm -rf "$1"; fi
	mkdir -p "$1"
	printf '%s' "$extra" > "$1/.chimera-flags"
}

engine_libs() {
	# the engine whole (its objects register themselves by static constructors),
	# its libraries in a group
	local dir="$1"
	local zd
	zd="$dir/src/libuzdoom.a"
	echo "-Wl,--whole-archive $zd -Wl,--no-whole-archive -Wl,--start-group"
	find "$dir" -name '*.a' ! -name libuzdoom.a | sort
	echo "-Wl,--end-group"
}
mesa_parts() {
	local dir="$mesa/$1"
	local target
	target="$(find "$dir/src/gallium/targets/osmesa" -name target.c.o | head -1)"
	[ -n "$target" ] || { echo "build-core: no Mesa in $dir (run setup-mesa.sh)" >&2; exit 1; }
	# Mesa and the LLVM its llvmpipe makes code with (build-llvm.sh), in one group
	local llvm="$root/build/llvm-$2/lib"
	ls "$llvm"/libLLVM*.a > /dev/null 2>&1 || { echo "build-core: no LLVM in $llvm (run build-llvm.sh $2)" >&2; exit 1; }
	echo "$target -Wl,--start-group"
	find "$dir" -name '*.a' | sort
	ls "$llvm"/libLLVM*.a | sort
	echo "-Wl,--end-group"
}
wraps="-Wl,--wrap=time -Wl,--wrap=pthread_create -Wl,--wrap=mkdir -Wl,--wrap=access -Wl,--wrap=getcwd -Wl,--wrap=unlink -Wl,--wrap=remove -Wl,--wrap=rename -Wl,--wrap=fopen -Wl,--wrap=open -Wl,--wrap=stat -Wl,--wrap=lstat -Wl,--wrap=rand -Wl,--wrap=srand -Wl,--wrap=scandir"
# LLVM's JIT asks the dynamic loader for the program itself (platform/jit-symbols.c)
wraps="$wraps -Wl,--wrap=dlopen -Wl,--wrap=dlsym -Wl,--wrap=dlclose"

case "$flavour" in
	native)
		b="$root/build/native-cmake"
		fresh_tree "$b"
		cmake -S "$src" -B "$b" "${cmake_common[@]}" > "$root/build/native-cmake.log" 2>&1 || { tail -40 "$root/build/native-cmake.log" >&2; exit 1; }
		ninja -C "$b" -j "$jobs"
		[ -f "$b/src/libuzdoom.a" ] || { echo "build-core: no engine library in $b/src" >&2; exit 1; }
		out="$root/build/native"
		mkdir -p "$out/data"
		cp "$b/uzdoom.pk3" "$b/game_support.pk3" "$out/data/"
		gcc -O2 -c -o "$out/chimera_seams.o" "$plat/chimera_seams.c" -I"$plat"
		gcc -O2 -c -o "$out/jit-symbols.o" "$plat/jit-symbols.c"
		# the sandbox's own math functions (make-native-libm.sh): the two
		# builds compute alike, Mesa's and the engine's math included
		[ -f "$root/build/native-libm/libchimera-m.a" ] || bash "$here/make-native-libm.sh" "$minibox"
		# shellcheck disable=SC2046
		g++ -O2 -no-pie -o "$out/run-native" "$here/run-native.cpp" -I"$here" "$out/chimera_seams.o" "$out/jit-symbols.o" \
			$(engine_libs "$b") $(mesa_parts build-native native) "$root/build/native-libm/libchimera-m.a" \
			$(cat "$root/build/native-libm/wrap-flags") $wraps \
			-static-libstdc++ -static-libgcc -lpthread -ldl -lm
		echo "build-core: $out/run-native"
		;;
	guest)
		[ -f "$root/build/native-cmake/ImportExecutables.cmake" ] || { echo "build-core: build the native flavour first" >&2; exit 1; }
		mb_cpp="$minibox/build/meson-cpp"
		sr="$mb_cpp/guest-sysroot"
		[ -f "$sr/lib/libstdc++.a" ] || { echo "build-core: miniBox's C++ guest toolchain is missing ($sr)" >&2; exit 1; }
		b="$root/build/guest-cmake"
		fresh_tree "$b"
		[ -d "$mesa/uapi-include/linux" ] || { echo "build-core: no $mesa/uapi-include (setup-mesa.sh makes it)" >&2; exit 1; }
		export MINIBOX_UAPI="$mesa/uapi-include"
		MINIBOX_SYSROOT="$sr" cmake -S "$src" -B "$b" "${cmake_common[@]}" \
			"-DCMAKE_TOOLCHAIN_FILE=$here/guest-toolchain.cmake" \
			"-DIMPORT_EXECUTABLES=$root/build/native-cmake/ImportExecutables.cmake" \
			-DSTRICMP_EXISTS=OFF -DSTRNICMP_EXISTS=OFF -DITOA_EXISTS=OFF \
			> "$root/build/guest-cmake.log" 2>&1 || { tail -40 "$root/build/guest-cmake.log" >&2; exit 1; }
		MINIBOX_SYSROOT="$sr" ninja -C "$b" -j "$jobs" zdoom
		[ -f "$b/src/libuzdoom.a" ] || { echo "build-core: no engine library in $b/src" >&2; exit 1; }
		out="$root/build/guest"
		mkdir -p "$out"
		gflags="-specs $sr/lib/musl-gcc.specs -O2 -mcmodel=large -mno-red-zone -mno-tls-direct-seg-refs -mstack-protector-guard=global -fno-stack-protector -fno-pic -fno-pie -fcf-protection=none"
		gcc $gflags -DCHIMERA_GUEST -c -o "$out/chimera_seams.o" "$plat/chimera_seams.c" -I"$plat"
		gcc $gflags -c -o "$out/jit-symbols.o" "$plat/jit-symbols.c"
		gccver="$(gcc -dumpfullversion)"
		g++ $gflags -fexceptions -I"$sr/include/c++/$gccver" -I"$sr/include/c++/$gccver/x86_64-linux-musl" \
			-I"$minibox/extern/emulibc" -I"$minibox/source/guest/include" -I"$here" \
			-c -o "$out/wbx-entry.o" "$here/wbx-entry.cpp"
		# shellcheck disable=SC2046
		g++ -specs "$sr/lib/musl-gcc.specs" -static -no-pie \
			-Wl,--eh-frame-hdr -Wl,-O2 -Wl,--no-relax -Wl,--strip-debug -Wl,-z,stack-size=8388608 \
			-T "$minibox/source/guest/linkscript.T" \
			-Wl,-u,pthread_mutexattr_init -Wl,-u,pthread_mutexattr_settype -Wl,-u,pthread_mutexattr_destroy \
			-Wl,-u,pthread_once -Wl,-u,pthread_cond_wait -Wl,-u,pthread_cond_broadcast -Wl,-u,pthread_key_create \
			-o "$out/core.wbx.tmp" "$out/wbx-entry.o" "$out/chimera_seams.o" "$out/jit-symbols.o" \
			$(engine_libs "$b") $(mesa_parts build-guest2 guest) \
			"$mb_cpp/source/guest/cxxglue.c.o" "$mb_cpp/source/guest/emulibc.c.o" $wraps \
			-L"$sr/lib" -lstdc++ -lm -lgcc -lgcc_eh -lc
		# the machine's specification must be a symbol the host finds: a C++
		# const at namespace scope is internal (a local, mangled name), and
		# then the host runs the core as version 2 without a word
		spec="$(nm "$out/core.wbx.tmp" | awk '$3 == "__wbx_machine_spec" { print $2 }')"
		[ "$spec" = R ] || {
			echo "build-core: core.wbx has no global __wbx_machine_spec" >&2; exit 1; }
		python3 "$minibox/source/guest/wbx-tp-rewrite.py" "$out/core.wbx.tmp"
		sh "$minibox/source/guest/check-wbx.sh" "$out/core.wbx.tmp"
		mv "$out/core.wbx.tmp" "$out/core.wbx"
		mbhost="$minibox/build/meson-linux/source/host"
		gcc -O2 -g -Wall -o "$out/run-wbx" "$here/run-wbx.c" -I"$here" -I"$minibox/source/host" \
			"$mbhost/libminiboxhost.so" -Wl,-rpath,"$mbhost"
		echo "build-core: $out/core.wbx ($(du -h "$out/core.wbx" | cut -f1)), $out/run-wbx"
		;;
esac
