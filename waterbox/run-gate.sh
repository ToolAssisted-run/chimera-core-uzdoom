#!/bin/bash
# The core gate: the native reference (build/native/run-native) against the
# core in miniBox's sandbox (build/guest/run-wbx, core.wbx), leg by leg, each
# saying what it compared. Freedoom 0.13.0 is the game (tests/fetch-freedoom.sh,
# free for CI); Reelism 2 is tried when REELISM2_PK3 and DOOM2_WAD name the
# files (they may not be given to CI), and SKIPs otherwise.
#
# Usage: ./run-gate.sh   (build-core.sh native and guest first)
#
# GATE_BREAK=all (or a leg's name) breaks each leg on purpose, to see it fail
# (Chimera's docs/gates.md): the run a leg compares against gets the input one
# frame late, the sound check a silent recording, the controls check the idle
# run twice, the sticks check every analog binding turned the other way, the
# mouse check the mouse's bindings turned the other way, the
# refusals (and the OpenGL leg's) a project that has what they
# refuse, the saved games test a run given the save that never loads it, and
# its refusal a real saved game.
set -u
# Every run gets the locale GitHub's runner sets, here and on any other
# computer. No environment variable of the host's may reach the machine (the
# sandbox gives the core none, and run-native clears its own); if this one
# did, UZDoom would take its language from it and save its games' fields in
# another order, and the saved games test would fail.
unset LC_ALL LC_MESSAGES
export LANG=C.UTF-8
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
rn="$root/build/native/run-native"
rw="$root/build/guest/run-wbx"
wbx="$root/build/guest/core.wbx"
work="$root/build/gate"
rm -rf "$work"
mkdir -p "$work"
ok=0; failed=0; skipped=0
report() {
	printf "%-22s %-5s %s\n" "$1" "$2" "$3"
	case "$2" in PASS) ok=$((ok+1)) ;; SKIP) skipped=$((skipped+1)) ;; *) failed=$((failed+1)) ;; esac
}
[ -x "$rn" ] && [ -x "$rw" ] && [ -f "$wbx" ] || { echo "build both flavours first (build-core.sh native, guest)" >&2; exit 1; }
fd2="$(sh "$here/tests/fetch-freedoom.sh")" || { echo "no Freedoom" >&2; exit 1; }
walk="$here/tests/walk.txt"
late="$work/walk-late.txt"
awk '/^#/ { print; next } NF >= 3 { $1 += 1; $2 += 1; print }' "$walk" > "$late"
broken() { [ "${GATE_BREAK:-}" = all ] || [ "${GATE_BREAK:-}" = "$1" ]; }
input_for() { if broken "$1"; then echo "$late"; else echo "$walk"; fi; }

# mkwork <name> <iwad> <settings json> [file...]: a work dir as Chimera mounts a project
mkwork() {
	local d="$work/$1" iwad="$2" settings="$3"
	shift 3
	mkdir -p "$d"
	cp "$root/build/native/data/uzdoom.pk3" "$root/build/native/data/game_support.pk3" "$d/"
	ln -sf "$iwad" "$d/$(basename "$iwad")"
	local files=""
	for f in "$@"; do ln -sf "$f" "$d/$(basename "$f")"; files="$files${files:+,}\"$(basename "$f")\""; done
	printf '{"iwad": ["%s"], "files": [%s]}' "$(basename "$iwad")" "$files" > "$d/slots"
	printf '%s' "$settings" > "$d/settings"
}
digests() { grep -E '^frame ' "$1"; }

mkwork fd2 "$fd2" '{"startMap": "MAP01", "skill": "4"}'

# ---- native and sandbox: the same machine ----
"$rn" "$work/fd2" --frames 700 --input "$walk" --audio "$work/native.snd" --dump-state "$work/native.gs" > "$work/native.log" 2>&1
"$rw" "$wbx" "$work/fd2" --frames 700 --input "$(input_for native=sandbox)" --audio "$work/wbx.snd" --dump-state "$work/wbx.gs" > "$work/wbx.log" 2>&1
n="$(digests "$work/native.log" | wc -l)"
if [ "$n" -eq 20 ] && [ "$(digests "$work/native.log")" = "$(digests "$work/wbx.log")" ] && cmp -s "$work/native.gs" "$work/wbx.gs"; then
	report "native=sandbox" PASS "Freedoom MAP01 played 700 frames: the picture, the sound, the Game State and the tic agree at every 35th frame ($(grep 'frames/s' "$work/wbx.log"))"
else
	report "native=sandbox" FAIL "$(diff <(digests "$work/native.log") <(digests "$work/wbx.log") | head -3 | tr '\n' ' ') (build/gate/*.log)"
fi

# ---- the sound is there ----
snd="$work/wbx.snd"
if broken sound; then head -c 4410000 /dev/zero > "$work/silent.snd"; snd="$work/silent.snd"; fi
loud="$(python3 -c "
import sys, array
a = array.array('h', open(sys.argv[1], 'rb').read())
print(sum(1 for x in a if abs(x) > 64) * 100 // max(1, len(a)))" "$snd")"
if [ "$loud" -ge 5 ]; then
	report "sound" PASS "the sandbox's 700 frames of sound: $loud% of the samples are not silence (music and effects), and native=sandbox compared them"
else
	report "sound" FAIL "only $loud% of the samples are not silence"
fi

# ---- the controls reach the game ----
"$rw" "$wbx" "$work/fd2" --frames 700 --digest-every 700 --dump-state "$work/idle.gs" > "$work/idle.log" 2>&1
moved="$(python3 -c "
import struct, sys
def pos(p):
    d = open(p, 'rb').read()
    return struct.unpack_from('<3d', d, 16)
a, b = pos(sys.argv[1]), pos(sys.argv[2])
print('%.1f %.1f -> %.1f %.1f' % (a[0], a[1], b[0], b[1]) if (abs(a[0]-b[0]) + abs(a[1]-b[1])) > 64 else '')" "$work/idle.gs" "$(broken controls && echo "$work/idle.gs" || echo "$work/wbx.gs")")"
if [ -n "$moved" ]; then
	report "controls" PASS "the tic command moved the player: at frame 700 idle and played ($moved)"
else
	report "controls" FAIL "the player is where the idle run left it"
fi

# ---- a game controller's sticks go the way their keys go (Chimera issue 748) ----
# Each stick pushed one way, turned into the controls' values as Chimera does
# with the package's default bindings (tests/sticks.py), against the key for
# that way and a run with nothing held.
sticks="$work/sticks"
mkdir -p "$sticks"
python3 "$here/tests/sticks.py" inputs "$here/default_keybinds.json" "$here/waterbox.config" "$sticks" \
	$(broken sticks && echo --flip)
for i in "$sticks"/*.txt; do
	"$rw" "$wbx" "$work/fd2" --frames 120 --input "$i" --digest-every 120 --dump-state "${i%.txt}.gs" > "${i%.txt}.log" 2>&1 &
done
wait
if python3 "$here/tests/sticks.py" check "$sticks" > "$sticks/check.txt" 2>&1; then
	report "sticks" PASS "$(tr '\n' ';' < "$sticks/check.txt")"
else
	report "sticks" FAIL "$(grep -v '^ok' "$sticks/check.txt" | tr '\n' ';')"
fi

# ---- the mouse turns and looks as UZDoom's own (Chimera issue 757) ----
# The mouse moved, turned into Mouse Turn and Mouse Look as Chimera does with
# the package's default bindings (tests/mouse.py), against UZDoom's own mouse
# at its defaults, and added to what the right stick turns.
mouse="$work/mouse"
mkdir -p "$mouse"
python3 "$here/tests/mouse.py" inputs "$here/default_keybinds.json" "$here/waterbox.config" "$mouse" \
	$(broken mouse && echo --flip)
for i in "$mouse"/*.txt; do
	"$rw" "$wbx" "$work/fd2" --frames 120 --input "$i" --digest-every 120 --dump-state "${i%.txt}.gs" > "${i%.txt}.log" 2>&1 &
done
wait
if python3 "$here/tests/mouse.py" check "$mouse" > "$mouse/check.txt" 2>&1; then
	report "mouse" PASS "$(tr '\n' ';' < "$mouse/check.txt")"
else
	report "mouse" FAIL "$(grep -v '^ok' "$mouse/check.txt" | tr '\n' ';')"
fi

# ---- savestates ----
"$rw" "$wbx" "$work/fd2" --frames 140 --input "$walk" > "$work/straight.log" 2>&1
"$rw" "$wbx" "$work/fd2" --frames 140 --input "$(input_for rerecord)" --rerecord > "$work/rerecord.log" 2>&1
if [ "$(digests "$work/straight.log" | wc -l)" -eq 4 ] && [ "$(digests "$work/straight.log")" = "$(digests "$work/rerecord.log")" ]; then
	report "rerecord" PASS "saving and loading the whole machine before each of 140 frames changes nothing"
else
	report "rerecord" FAIL "$(diff <(digests "$work/straight.log") <(digests "$work/rerecord.log") | head -2 | tr '\n' ' ')"
fi
"$rw" "$wbx" "$work/fd2" --frames 140 --input "$(input_for session)" --session-at 70 > "$work/session.log" 2>&1
if [ "$(digests "$work/straight.log")" = "$(digests "$work/session.log")" ] && grep -q "loaded in a new host" "$work/session.log"; then
	report "session" PASS "$(grep -o 'state of [0-9]* bytes' "$work/session.log") saved at frame 70 finishes the run in a new host as the straight run"
else
	report "session" FAIL "$(diff <(digests "$work/straight.log") <(digests "$work/session.log") | head -2 | tr '\n' ' ')"
fi

# ---- the clock is the machine's ----
"$rw" "$wbx" "$work/fd2" --frames 140 --input "$(input_for clock)" --stall-ms 40 > "$work/stall.log" 2>&1
if [ "$(digests "$work/straight.log")" = "$(digests "$work/stall.log")" ]; then
	report "clock" PASS "40 ms of the host's time before every frame: the machine runs the same 140 frames"
else
	report "clock" FAIL "$(diff <(digests "$work/straight.log") <(digests "$work/stall.log") | head -2 | tr '\n' ' ')"
fi

# ---- the processor UZDoom sees is the core's, not the computer's ----
# UZDoom asks the processor what it is at startup (CheckCPUID) and keeps the
# answers in the machine's memory: patch 0011 gives one fixed answer instead.
# The same 140 frames run twice, each pinned to a different processor core of
# this computer (UZDoom would have kept that core's number, its APIC id), and
# a state is stored at frame 140: the two states must be the same bytes, and
# the answers in them (tests/cpu-fields.py, at the symbol CPU) the fixed ones.
cpus=($(python3 -c 'import os; print(*sorted(os.sched_getaffinity(0)))'))
cpu_a="${cpus[0]}" cpu_b="${cpus[${#cpus[@]}-1]}"
taskset -c "$cpu_a" "$rw" "$wbx" "$work/fd2" --frames 140 --input "$walk" --save-state-at 140 "$work/cpu-a.state" > "$work/cpu-a.log" 2>&1
taskset -c "$cpu_b" "$rw" "$wbx" "$work/fd2" --frames 140 --input "$(input_for cpuid)" --save-state-at 140 "$work/cpu-b.state" > "$work/cpu-b.log" 2>&1
fields_a="$(python3 "$here/tests/cpu-fields.py" "$work/cpu-a.state" "$wbx" --expect-fixed 2>&1)"; fixed_a=$?
fields_b="$(python3 "$here/tests/cpu-fields.py" "$work/cpu-b.state" "$wbx" --expect-fixed 2>&1)"; fixed_b=$?
if [ "$cpu_a" = "$cpu_b" ]; then
	report "cpuid" FAIL "only one processor core to run on ($cpu_a): the test needs two"
elif [ "$fixed_a" -eq 0 ] && [ "$fixed_b" -eq 0 ] && cmp -s "$work/cpu-a.state" "$work/cpu-b.state"; then
	report "cpuid" PASS "states at frame 140 run on processor cores $cpu_a and $cpu_b are the same $(wc -c < "$work/cpu-a.state") bytes; UZDoom's processor in them: $(head -1 <<< "$fields_a")"
else
	report "cpuid" FAIL "states at frame 140 on processor cores $cpu_a and $cpu_b: $(cmp "$work/cpu-a.state" "$work/cpu-b.state" 2>&1 | head -1); on $cpu_a: $(tr '\n' ' ' <<< "$fields_a"); on $cpu_b: $(tr '\n' ' ' <<< "$fields_b")"
fi

# ---- text in a TrueType font: one text converter on every computer ----
# UZDoom converts text it draws in a TrueType font with simdutf, which would
# ask the processor (CPUID) which of its converters to use the first time and
# keep a pointer to it in the machine's memory. Patch 0012 builds only its
# plain C converter. A small mod (tests/ttf-text) draws a line in Hack, a
# TrueType font UZDoom carries, every frame. ttf-text: the mod's pictures are
# not Freedoom's alone (the text is drawn), native=sandbox, and core.wbx holds
# no other simdutf converter. ttf-cpuid: the processor answers the machine as
# one with SSE2 only, as one with AVX2 and no AVX-512, and as itself
# (run-wbx --cpuid-as); the states at frame 140 must be the same bytes and the
# machine may run no CPUID after its start. SKIP where the computer cannot
# make CPUID trap (Linux's CPUID faulting).
python3 -I -c "
import sys, zipfile
with zipfile.ZipFile(sys.argv[1], 'w') as z:
    for n in sys.argv[3:]: z.write(sys.argv[2] + '/' + n, n)" "$work/ttf-text.pk3" "$here/tests/ttf-text" zscript.txt mapinfo.txt
mkwork ttf "$fd2" '{"startMap": "MAP01", "skill": "4"}' "$work/ttf-text.pk3"
"$rn" "$work/ttf" --frames 140 --input "$walk" > "$work/ttf.native.log" 2>&1
"$rw" "$wbx" "$work/ttf" --frames 140 --input "$(input_for ttf-text)" > "$work/ttf.wbx.log" 2>&1
others="$(nm -C "$wbx" | grep -c 'simdutf::\(icelake\|haswell\|westmere\)::')"
fallback="$(nm -C "$wbx" | grep -c 'simdutf::fallback::')"
if [ "$(digests "$work/ttf.native.log" | wc -l)" -eq 4 ] && [ "$(digests "$work/ttf.native.log")" = "$(digests "$work/ttf.wbx.log")" ] \
	&& [ "$(digests "$work/ttf.wbx.log" | tail -1 | cut -d' ' -f8)" != "$(digests "$work/straight.log" | tail -1 | cut -d' ' -f8)" ] \
	&& [ "$others" -eq 0 ] && [ "$fallback" -gt 0 ]; then
	report "ttf-text" PASS "a mod draws Hack, a TrueType font, every frame of 140 (the picture is not Freedoom's alone; native=sandbox); core.wbx has simdutf's plain C converter only ($fallback symbols, 0 of its others)"
else
	report "ttf-text" FAIL "native=sandbox: $(diff <(digests "$work/ttf.native.log") <(digests "$work/ttf.wbx.log") | head -2 | tr '\n' ' '); picture at 140: $(digests "$work/ttf.wbx.log" | tail -1 | cut -d' ' -f8) (Freedoom alone $(digests "$work/straight.log" | tail -1 | cut -d' ' -f8)); simdutf converters in core.wbx: $fallback plain C, $others others"
fi
for p in sse2 avx2 host; do
	in="$walk"; [ "$p" = host ] && in="$(input_for ttf-cpuid)"
	"$rw" "$wbx" "$work/ttf" --frames 140 --input "$in" --cpuid-as "$p" --save-state-at 140 "$work/ttf-$p.state" > "$work/ttf-$p.log" 2>&1
done
asked() { sed -n 's/^cpuid: the machine asked [0-9]* times before the seal and \([0-9]*\) after.*/\1/p' "$1"; }
if grep -q "^cpuid-as: unavailable" "$work/ttf-sse2.log"; then
	report "ttf-cpuid" SKIP "$(grep -m1 '^cpuid-as: unavailable' "$work/ttf-sse2.log" | cut -d' ' -f3-)"
elif [ "$(asked "$work/ttf-sse2.log")" = 0 ] && [ "$(asked "$work/ttf-avx2.log")" = 0 ] && [ "$(asked "$work/ttf-host.log")" = 0 ] \
	&& cmp -s "$work/ttf-sse2.state" "$work/ttf-avx2.state" && cmp -s "$work/ttf-sse2.state" "$work/ttf-host.state"; then
	report "ttf-cpuid" PASS "the processor answering as SSE2 only, as AVX2 without AVX-512 and as itself: the states at frame 140 are the same $(wc -c < "$work/ttf-sse2.state") bytes, and the machine ran no CPUID after its start ($(grep -o 'asked [0-9]* times before the seal' "$work/ttf-host.log"))"
else
	report "ttf-cpuid" FAIL "states at frame 140: sse2 against avx2 $(cmp "$work/ttf-sse2.state" "$work/ttf-avx2.state" 2>&1 | head -1 | cut -d' ' -f3-), against host $(cmp "$work/ttf-sse2.state" "$work/ttf-host.state" 2>&1 | head -1 | cut -d' ' -f3-); CPUID after the start: $(asked "$work/ttf-sse2.log"), $(asked "$work/ttf-avx2.log"), $(asked "$work/ttf-host.log") (build/gate/ttf-*.log)"
fi

# ---- the menu's Quit Game does not end the machine ----
quit="$here/tests/quit.txt"
qlate="$work/quit-late.txt"
awk '/^#/ { print; next } NF >= 3 { $1 += 1; $2 += 1; print }' "$quit" > "$qlate"
"$rn" "$work/fd2" --frames 210 --input "$quit" > "$work/quit.native.log" 2>&1
"$rw" "$wbx" "$work/fd2" --frames 210 --input "$(broken quit && echo "$qlate" || echo "$quit")" --dump-state "$work/quit.gs" > "$work/quit.wbx.log" 2>&1
walked="$(python3 -c "
import struct, sys
def pos(p):
    d = open(p, 'rb').read()
    return struct.unpack_from('<3d', d, 16)
a, b = pos(sys.argv[1]), pos(sys.argv[2])
print('%.1f %.1f -> %.1f %.1f' % (a[0], a[1], b[0], b[1]) if (abs(a[0]-b[0]) + abs(a[1]-b[1])) > 64 else '')" "$work/idle.gs" "$work/quit.gs" 2>/dev/null)"
if [ "$(digests "$work/quit.native.log" | wc -l)" -eq 6 ] && [ "$(digests "$work/quit.native.log")" = "$(digests "$work/quit.wbx.log")" ] && [ -n "$walked" ]; then
	report "quit" PASS "Quit Game in the menu, answered Yes at frame 95: the game runs on to frame 210, the menu closed and the player walked ($walked); native=sandbox"
else
	report "quit" FAIL "$(grep -h "stopped at" "$work/quit.native.log" "$work/quit.wbx.log" | head -2 | tr '\n' ' ') $(diff <(digests "$work/quit.native.log") <(digests "$work/quit.wbx.log") | head -2 | tr '\n' ' ') walked: ${walked:-no}"
fi

# ---- the OpenGL setting: softpipe draws the 2D layer instead of llvmpipe ----
mkwork soft "$fd2" '{"startMap": "MAP01", "skill": "4", "opengl": "softpipe"}'
"$rn" "$work/soft" --frames 140 --input "$walk" > "$work/soft.native.log" 2>&1
"$rw" "$wbx" "$work/soft" --frames 140 --input "$(input_for opengl)" > "$work/soft.wbx.log" 2>&1
mkwork badgl "$fd2" "$(broken opengl && echo '{"opengl": "llvmpipe"}' || echo '{"opengl": "swrast"}')"
"$rw" "$wbx" "$work/badgl" --frames 1 > "$work/badgl.log" 2>&1
if [ "$(digests "$work/soft.native.log" | wc -l)" -eq 4 ] && [ "$(digests "$work/soft.native.log")" = "$(digests "$work/soft.wbx.log")" ] \
	&& grep -q "^loadError=error.setting_value.opengl.swrast$" "$work/badgl.log"; then
	report "opengl" PASS "softpipe: native=sandbox for 140 frames of Freedoom MAP01 ($(grep -o '[0-9.]* frames/s' "$work/soft.wbx.log")); a driver it does not know is refused"
else
	report "opengl" FAIL "$(diff <(digests "$work/soft.native.log") <(digests "$work/soft.wbx.log") | head -2 | tr '\n' ' ') $(grep -h loadError "$work/badgl.log")"
fi

# ---- saved games: Export Save Data and the Saved games slot (Chimera issue 790) ----
# A game saved from the menu (tests/save.txt) is what the export holds, the same
# bytes native and sandboxed; given back in the Saved games slot of another
# run, the export holds it again byte for byte, and Load Game in the menu
# (tests/load.txt) puts the player where it was saved, which is not where a
# run with no save starts.
sd="$work/savedata"
mkdir -p "$sd/native" "$sd/wbx" "$sd/back.out"
"$rn" "$work/fd2" --frames 300 --input "$here/tests/save.txt" --digest-every 300 --dump-state "$sd/saved.native.gs" \
	--savedata-out "$sd/native" > "$sd/save.native.log" 2>&1
"$rw" "$wbx" "$work/fd2" --frames 300 --input "$here/tests/save.txt" --digest-every 300 --dump-state "$sd/saved.gs" \
	--savedata-out "$sd/wbx" > "$sd/save.wbx.log" 2>&1
save="$(ls "$sd/wbx" | grep -m1 '^save.*\.zds$' || true)"
if [ -n "$save" ]; then
	mkwork back "$fd2" '{"startMap": "MAP01", "skill": "4"}'
	ln -sf "$sd/wbx/$save" "$work/back/$save"
	printf '{"iwad": ["%s"], "files": [], "savedata": ["%s"]}' "$(basename "$fd2")" "$save" > "$work/back/slots"
	"$rw" "$wbx" "$work/back" --frames 120 --input "$(broken savedata && echo /dev/null || echo "$here/tests/load.txt")" \
		--digest-every 120 --dump-state "$sd/loaded.gs" --savedata-out "$sd/back.out" > "$sd/load.wbx.log" 2>&1
	"$rw" "$wbx" "$work/fd2" --frames 120 --digest-every 120 --dump-state "$sd/fresh.gs" > "$sd/fresh.log" 2>&1
fi
# which parts of two saved games (zip files) differ, and where their first bytes do, for the failure text
zipdiff() { python3 -I -c "
import sys, zipfile
a, b = (zipfile.ZipFile(p) for p in sys.argv[1:3])
out = []
for n in sorted(set(a.namelist()) | set(b.namelist())):
    x = a.read(n) if n in a.namelist() else None
    y = b.read(n) if n in b.namelist() else None
    if x is None or y is None:
        out.append('%s only in %s' % (n, 'sandbox' if x is None else 'native'))
        continue
    ta, tb = a.getinfo(n).date_time, b.getinfo(n).date_time
    if x == y and ta == tb: continue
    i = next((k for k in range(min(len(x), len(y))) if x[k] != y[k]), min(len(x), len(y)))
    out.append('%s %d vs %d bytes, first difference at %d (%r vs %r), times %s vs %s' % (n, len(x), len(y), i, x[i:i+24], y[i:i+24], ta, tb))
print('; '.join(out) or 'same members, different zip bytes')" "$1" "$2" 2>&1 | head -c 600; }
where() { python3 -c "
import struct, sys
d = open(sys.argv[1], 'rb').read()
print('%.3f %.3f %.3f %.3f %d' % (struct.unpack_from('<3d', d, 16) + (struct.unpack_from('<d', d, 64)[0], struct.unpack_from('<i', d, 12)[0])))" "$1" 2>/dev/null; }
if [ -z "$save" ]; then
	report "savedata" FAIL "the menu's save made no .zds: $(grep '^savedata' "$sd/save.wbx.log" | tr '\n' ' ') (build/gate/savedata)"
elif ! cmp -s "$sd/native/$save" "$sd/wbx/$save"; then
	report "savedata" FAIL "native and sandbox exported different $save: $(zipdiff "$sd/native/$save" "$sd/wbx/$save")"
elif ! cmp -s "$sd/wbx/$save" "$sd/back.out/$save"; then
	report "savedata" FAIL "the save given back is not exported back as it was given ($(grep '^savedata\|loadError' "$sd/load.wbx.log" | tr '\n' ' '))"
elif [ "$(where "$sd/loaded.gs")" != "$(where "$sd/saved.gs")" ] || [ "$(where "$sd/fresh.gs")" = "$(where "$sd/saved.gs")" ]; then
	report "savedata" FAIL "after Load Game the player is at $(where "$sd/loaded.gs"), saved at $(where "$sd/saved.gs"), a fresh start at $(where "$sd/fresh.gs")"
else
	report "savedata" PASS "a game saved from the menu is exported as $save ($(wc -c < "$sd/wbx/$save") bytes, native=sandbox); given back in the Saved games slot it is exported again as given, and Load Game puts the player where it was saved ($(where "$sd/saved.gs"), x y z angle health), not at the start ($(where "$sd/fresh.gs"))"
fi
mkwork badsave "$fd2" '{}'
if broken savedata; then cp "$sd/wbx/$save" "$work/badsave/bad.zds" 2>/dev/null; else printf 'not a saved game' > "$work/badsave/bad.zds"; fi
printf '{"iwad": ["%s"], "files": [], "savedata": ["bad.zds"]}' "$(basename "$fd2")" > "$work/badsave/slots"
"$rw" "$wbx" "$work/badsave" --frames 1 > "$work/badsave.log" 2>&1
if grep -q "^loadError=error.not_a_save.bad.zds$" "$work/badsave.log"; then
	report "savedata:refusal" PASS "a file in the Saved games slot that is not a saved game is refused with its text's key"
else
	report "savedata:refusal" FAIL "$(grep -h 'loadError\|frames' "$work/badsave.log" | head -2 | tr '\n' ' ')"
fi

# ---- refusals ----
mkwork noiwad "$fd2" '{}'
broken refusals || printf '{"iwad": [], "files": []}' > "$work/noiwad/slots"
"$rw" "$wbx" "$work/noiwad" --frames 1 > "$work/noiwad.log" 2>&1
mkwork skill "$fd2" "$(broken refusals && echo '{"skill": "3"}' || echo '{"skill": "9"}')"
"$rw" "$wbx" "$work/skill" --frames 1 > "$work/skill.log" 2>&1
if grep -q "^loadError=error.no_iwad$" "$work/noiwad.log" && grep -q "^loadError=error.setting_range.skill.9.1.5$" "$work/skill.log"; then
	report "refusals" PASS "no IWAD, and a skill of 9: Init refuses each with its text's key"
else
	report "refusals" FAIL "$(grep -h loadError "$work/noiwad.log" "$work/skill.log" | tr '\n' ' ')"
fi

# ---- a heavy ZScript mod (local only) ----
if [ -n "${REELISM2_PK3:-}" ] && [ -f "${REELISM2_PK3:-}" ] && [ -f "${DOOM2_WAD:-}" ]; then
	mkwork reel "$DOOM2_WAD" '{"skill": "3"}' "$REELISM2_PK3"
	"$rn" "$work/reel" --frames 350 --input "$here/tests/fight.txt" > "$work/reel.native.log" 2>&1
	"$rw" "$wbx" "$work/reel" --frames 350 --input "$here/tests/fight.txt" --measure-every 350 > "$work/reel.wbx.log" 2>&1
	if [ "$(digests "$work/reel.native.log" | wc -l)" -eq 10 ] && [ "$(digests "$work/reel.native.log")" = "$(digests "$work/reel.wbx.log")" ]; then
		report "reelism2" PASS "Reelism 2 on DOOM2.WAD, 350 frames: native=sandbox; $(grep -o 'bytes [0-9]* save [0-9.]* ms' "$work/reel.wbx.log")"
	else
		report "reelism2" FAIL "$(diff <(digests "$work/reel.native.log") <(digests "$work/reel.wbx.log") | head -2 | tr '\n' ' ')"
	fi
else
	report "reelism2" SKIP "REELISM2_PK3 and DOOM2_WAD not given (the files may not go to CI)"
fi

echo
echo "$ok ok, $failed failed, $skipped skipped"
[ "$failed" -eq 0 ]
