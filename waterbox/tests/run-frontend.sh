#!/bin/bash
# The frontend gate: the package as Chimera loads it, playing Freedoom
# (tests/fetch-freedoom.sh, free for CI) from a movie, against the native
# reference (build/native/run-native):
#
# - chimera-run (the engine, no window): a project made from the movie, its
#   Game State and last picture the native reference's;
# - Chimera's window, run headless: the same project opened and played
#   through Lua (frontend.lua), its Game State the reference's; the core's
#   own refusal shown as its text; the package's bindings the machine's;
#   nothing written under the Chimera checkout;
# - Chimera's contract tests (test-packages) on the package.
#
# Usage: ./run-frontend.sh [--chimera-root <path>] [-m <miniBox dir>]
#
# FRONTEND_BREAK=1 breaks each leg on purpose, to see it fail: the movie one
# frame late, a refusal-less project for the refusal, a binding changed in
# what the keybinds are compared with.
set -u
# The locale GitHub's runner sets, here and on any other computer: it must
# not reach the machine (run-gate.sh says why).
unset LC_ALL LC_MESSAGES
export LANG=C.UTF-8
here="$(cd "$(dirname "$0")" && pwd)"
wb="$(cd "$here/.." && pwd)"
root="$(cd "$wb/.." && pwd)"
chimera_root=""
mb="${MINIBOX_DIR:-}"
while [ $# -gt 0 ]; do
	case "$1" in
		--chimera-root) chimera_root="$2"; shift ;;
		-m) mb="$2"; shift ;;
		*) echo "unknown option: $1" >&2; exit 2 ;;
	esac
	shift
done
[ -n "$chimera_root" ] && [ -d "$chimera_root" ] || { echo "pass --chimera-root <chimera checkout>" >&2; exit 1; }
chimera_root="$(cd "$chimera_root" && pwd)"
[ -n "$mb" ] || mb="$chimera_root/extern/chimera-common-minibox"
chimera_exe="$chimera_root/build/meson-linux/source/ui/chimera"
crun="$chimera_root/build/dll/chimera-run"
tp="$chimera_root/build/meson-linux/source/ui/test-packages"
rn="$root/build/native/run-native"
work="$root/build/frontend"
rm -rf "$work"
mkdir -p "$work"
ok=0; failed=0; skipped=0
report() {
	printf "%-22s %-6s %s\n" "$1" "$2" "$3"
	case "$2" in PASS) ok=$((ok+1)) ;; SKIP) skipped=$((skipped+1)) ;; *) failed=$((failed+1)) ;; esac
}
[ -x "$rn" ] || { echo "native reference not built (build-core.sh native)" >&2; exit 1; }

# ---- the package ----
if bash "$wb/build-package.sh" -m "$mb" -o "$work/pkg" > "$work/package.log" 2>&1; then
	report "package" PASS "$(grep 'package sha1' "$work/package.log")"
else
	report "package" FAIL "see build/frontend/package.log"; echo; echo "$ok ok, $failed failed"; exit 1
fi
pkg="$work/pkg/uzdoom.chimeraCore"

# ---- the contract tests ----
if [ -x "$tp" ]; then
	if "$tp" "$work/pkg" > "$work/contract.log" 2>&1; then
		report "contract" PASS "$(tail -1 "$work/contract.log")"
	else
		report "contract" FAIL "$(grep -m3 -i 'fail\|wrong' "$work/contract.log" | tr '\n' ' ' | cut -c1-300)"
	fi
else
	report "contract" SKIP "no test-packages at $tp"
fi

fd2="$(sh "$here/fetch-freedoom.sh")"
settings='{"startMap": "MAP01", "skill": "4"}'
frames=350
# the native reference: a work dir as Chimera mounts the project
mkdir -p "$work/native"
cp "$root/build/native/data/uzdoom.pk3" "$root/build/native/data/game_support.pk3" "$work/native/"
cp "$fd2" "$work/native/freedoom2.wad"
printf '{"iwad": ["freedoom2.wad"], "files": []}' > "$work/native/slots"
printf '%s' "$settings" > "$work/native/settings"
"$rn" "$work/native" --frames "$frames" --input "$here/walk.txt" --dump-state "$work/native.gs" \
	--shot "$frames" "$work/native.last.tga" > "$work/native.log" 2>&1
movie_input="$here/walk.txt"
if [ -n "${FRONTEND_BREAK:-}" ]; then
	awk '/^#/ { print; next } NF >= 3 { $1 += 1; $2 += 1; print }' "$here/walk.txt" > "$work/walk-late.txt"
	movie_input="$work/walk-late.txt"
fi
python3 "$here/make-movie.py" "$pkg" "$movie_input" "$frames" "$work/walk.movie"
cp "$fd2" "$work/freedoom2.wad"

# ---- chimera-run ----
if [ ! -x "$crun" ]; then
	report "engine:movie" SKIP "no chimera-run at $crun"
else
	( cd "$work" && "$crun" --new-project "$work/walk.chimeraProject" "$pkg" --file "iwad=$work/freedoom2.wad" \
		--movie "$work/walk.movie" --settings "$settings" > "$work/make.log" 2>&1 &&
	  "$crun" --project "$work/walk.chimeraProject" "$pkg" --dump "Game State=$work/run.gs" \
		--screenshot "$((frames - 1))=$work/run.last.tga" --meta "$work/run.meta" > "$work/run.log" 2>&1 )
	if grep -q '^status=OK' "$work/run.meta" 2>/dev/null && cmp -s "$work/native.gs" "$work/run.gs" &&
	   python3 "$here/compare-pictures.py" "$work/native.last.tga" "$work/run.last.tga" > "$work/run.pic" 2>&1; then
		report "engine:movie" PASS "$frames frames of Freedoom MAP01 from a movie made into a project: the Game State and the last picture are the reference's"
	else
		report "engine:movie" FAIL "$(grep -m1 detail= "$work/run.meta" 2>/dev/null) $(cat "$work/run.pic" 2>/dev/null) (build/frontend/make.log, run.log)"
	fi
	# a Turbo seek runs frames without drawing them and stores states on the
	# way: each must be the same bytes as a state stored after the same frames
	# drawn (Chimera's turbo states check)
	( cd "$work" && "$crun" --project "$work/walk.chimeraProject" "$pkg" --check-turbo-states 100,200,$frames > "$work/turbo.log" 2>&1 )
	turbo_rc=$?
	turbo="$(sed -n 's/^turbo-states frame \([0-9]*\): \(the same\|differs\).*/\1 \2/p' "$work/turbo.log" | paste -sd, -)"
	if [ "$turbo_rc" = 0 ] && [ "$(grep -c ': the same' "$work/turbo.log")" = 3 ]; then
		report "engine:turbo-states" PASS "states at frames 100, 200 and $frames of the movie are the same bytes drawn or not ($turbo)"
	else
		report "engine:turbo-states" FAIL "${turbo:-no answer}: $(grep '^turbo-states  ' "$work/turbo.log" | head -3 | tr '\n' ' ') (build/frontend/turbo.log)"
	fi
fi

# ---- a movie made before Mouse Turn and Mouse Look (Chimera issue 757) ----
# Its LogKey has no mouse columns, so every column after the axes sits two
# places off from where the core now has it. Chimera reads a movie by its
# LogKey's names, so it plays as it did: the reference's Game State.
if [ ! -x "$crun" ]; then
	report "engine:old-movie" SKIP "no chimera-run at $crun"
else
	python3 "$here/make-movie.py" "$pkg" "$movie_input" "$frames" "$work/old.movie" --without "P1 Mouse Turn,P1 Mouse Look"
	if [ -n "${FRONTEND_BREAK:-}" ]; then
		# read by place instead of by name: the LogKey names the new controls, the lines are the old ones
		python3 "$here/make-movie.py" "$pkg" "$movie_input" "$frames" "$work/new.movie"
		{ sed -n 1,2p "$work/new.movie"; sed -n '3,$p' "$work/old.movie"; } > "$work/old.movie.broken"
		mv "$work/old.movie.broken" "$work/old.movie"
	fi
	( cd "$work" && "$crun" --new-project "$work/old.chimeraProject" "$pkg" --file "iwad=$work/freedoom2.wad" \
		--movie "$work/old.movie" --settings "$settings" > "$work/old-make.log" 2>&1 &&
	  "$crun" --project "$work/old.chimeraProject" "$pkg" --dump "Game State=$work/old.gs" --meta "$work/old.meta" > "$work/old.log" 2>&1 )
	if grep -q '^status=OK' "$work/old.meta" 2>/dev/null && cmp -s "$work/native.gs" "$work/old.gs"; then
		report "engine:old-movie" PASS "a movie whose LogKey has no Mouse Turn or Mouse Look ($(sed -n 2p "$work/old.movie" | tr '|' '\n' | grep -c .) names) plays $frames frames of Freedoom MAP01 to the reference's Game State"
	else
		report "engine:old-movie" FAIL "$(grep -m1 detail= "$work/old.meta" 2>/dev/null) the Game State is not the reference's (build/frontend/old-make.log, old.log)"
	fi
fi

# ---- saved games through Chimera (Chimera issue 790) ----
# A movie that saves the game from the menu, played by chimera-run with
# --export-savedata: Chimera's engine exports the save, the native reference's
# bytes. That save zipped as the core's Export Save Data window writes it (one
# stored file under its own name) and given to a new project's Saved games
# slot, which Chimera opens: the project's export holds it again, and a movie
# loading it from the menu puts the player where the reference saved it.
if [ ! -x "$crun" ]; then
	report "engine:savedata" SKIP "no chimera-run at $crun"
else
	sd="$work/savedata"
	mkdir -p "$sd/native" "$sd/out1" "$sd/out2"
	"$rn" "$work/native" --frames 300 --input "$here/save.txt" --digest-every 300 --dump-state "$sd/saved.gs" \
		--savedata-out "$sd/native" > "$sd/native.log" 2>&1
	python3 "$here/make-movie.py" "$pkg" "$here/save.txt" 300 "$sd/save.movie"
	python3 "$here/make-movie.py" "$pkg" "$([ -n "${FRONTEND_BREAK:-}" ] && echo /dev/null || echo "$here/load.txt")" 120 "$sd/load.movie"
	( cd "$work" && "$crun" --new-project "$sd/save.chimeraProject" "$pkg" --file "iwad=$work/freedoom2.wad" \
		--movie "$sd/save.movie" --settings "$settings" > "$sd/save-make.log" 2>&1 &&
	  "$crun" --project "$sd/save.chimeraProject" "$pkg" --files "$work" --export-savedata "$sd/out1" --meta "$sd/save.meta" > "$sd/save.log" 2>&1 )
	save="$(ls "$sd/native" 2>/dev/null | grep -m1 '^save.*\.zds$' || true)"
	if [ -n "$save" ] && cmp -s "$sd/native/$save" "$sd/out1/$save"; then
		python3 -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_STORED); z.write(sys.argv[2], sys.argv[3]); z.close()" \
			"$sd/saves.zip" "$sd/out1/$save" "$save"
		( cd "$work" && "$crun" --new-project "$sd/load.chimeraProject" "$pkg" --file "iwad=$work/freedoom2.wad" \
			--file "savedata=$sd/saves.zip" --movie "$sd/load.movie" --settings "$settings" > "$sd/load-make.log" 2>&1 &&
		  "$crun" --project "$sd/load.chimeraProject" "$pkg" --files "$work" --export-savedata "$sd/out2" --dump "Game State=$sd/loaded.gs" \
			--meta "$sd/load.meta" > "$sd/load.log" 2>&1 )
	fi
	where() { python3 -c "
import struct, sys
d = open(sys.argv[1], 'rb').read()
print('%.3f %.3f %.3f %.3f %d' % (struct.unpack_from('<3d', d, 16) + (struct.unpack_from('<d', d, 64)[0], struct.unpack_from('<i', d, 12)[0])))" "$1" 2>/dev/null; }
	if [ -z "$save" ] || ! cmp -s "$sd/native/$save" "$sd/out1/$save"; then
		report "engine:savedata" FAIL "the export of the saving movie is not the reference's ${save:-(no save)} (build/frontend/savedata/save.log)"
	elif ! grep -q '^status=OK' "$sd/load.meta" 2>/dev/null || ! cmp -s "$sd/out1/$save" "$sd/out2/$save"; then
		report "engine:savedata" FAIL "the project given the zip did not export the save again ($(grep -m1 detail= "$sd/load.meta" 2>/dev/null))"
	elif [ "$(where "$sd/loaded.gs")" != "$(where "$sd/saved.gs")" ]; then
		report "engine:savedata" FAIL "after Load Game the player is at $(where "$sd/loaded.gs"), the reference saved at $(where "$sd/saved.gs")"
	else
		report "engine:savedata" PASS "chimera-run exported $save, the reference's bytes; zipped and given to a project's Saved games slot, it is exported again as given, and Load Game puts the player where it was saved ($(where "$sd/saved.gs"))"
	fi
fi

# ---- Chimera's window ----
if [ ! -x "$chimera_exe" ] || [ ! -f "$work/walk.chimeraProject" ]; then
	report "gui" SKIP "Chimera not built, or no project: $chimera_exe"
	echo; echo "$ok ok, $failed failed, $skipped skipped"; [ "$failed" -eq 0 ]; exit
fi
export ALSOFT_DRIVERS=null CHIMERA_CORES_DIR="$work/pkg" CHIMERA_QT_CACHE="$work/qt-cache" CHIMERA_QT_RECOVERY="$work/qt-recovery" \
	CHIMERA_QT_HASHES="$work/qt-file-hashes.txt" CHIMERA_QT_CHIMERA_SETTINGS="$work/no-chimera-config.ini"
export MINIBOX_LOG="$work/minibox.log"
config="$work/settings.json"
python3 -c "import json, sys; json.dump({'paths.base': sys.argv[2]}, open(sys.argv[1], 'w'), indent=2)" "$config" "$work"
touch "$work/configured"
gui() {
	local tag="$1" project="$2" nframes="$3" lua="${4:-$here/frontend.lua}"
	mkdir -p "$work/$tag"
	printf 'frames=%s\nout=%s\nmeta=%s\n' "$nframes" "$work/$tag" "$work/$tag/meta.txt" > "$work/$tag/job.txt"
	( cd "$work" && MINIHAWK_JOB="$work/$tag/job.txt" timeout 600 "$chimera_exe" --headless "--config=$config" \
		"--core=$pkg" "--project=$project" "--lua=$lua" ) > "$work/$tag.log" 2>&1
	echo $?
}
meta() { sed -n "s/^$2=//p" "$work/$1/meta.txt" 2>/dev/null; }

gui gui "$work/walk.chimeraProject" "$frames" > /dev/null
if [ "$(meta gui status)" = "OK" ] && cmp -s "$work/native.gs" "$work/gui/gamestate.bin"; then
	report "gui:project" PASS "the project opened in Chimera: after $(meta gui frames) frames ($(meta gui lag) lag) the Game State is the reference's"
else
	report "gui:project" FAIL "status $(meta gui status) $(meta gui detail) (build/frontend/gui.log)"
fi

# the core's own refusal reaches the window: a skill the core does not take
python3 - "$work/walk.chimeraProject" "$work/skill.chimeraProject" <<'PY'
import json, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
p = json.loads(z.read("project.json"))
import os
p["settings"]["skill"] = "3" if os.environ.get("FRONTEND_BREAK") else "9"
with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_DEFLATED) as o:
    o.writestr("project.json", json.dumps(p, indent="\t"))
    for name in z.namelist():
        if name != "project.json":
            o.writestr(name, z.read(name))
PY
code="$(gui refuse "$work/skill.chimeraProject" 10)"
if grep -q "The setting skill is 9. It goes from 1 to 5." "$work/refuse.log"; then
	report "gui:refusal" PASS "the core's load error is the text Chimera shows (exit $code)"
else
	report "gui:refusal" FAIL "exit $code; $(grep -m1 -i 'skill\|error' "$work/refuse.log" | cut -c1-120)"
fi

# the bindings the package ships are the machine's when nobody changed them
printf 'out=%s/keys.controls.json\nmeta=%s/keys.meta.txt\n' "$work" "$work" > "$work/job.keys.txt"
( cd "$work" && MINIHAWK_JOB="$work/job.keys.txt" timeout 300 "$chimera_exe" --headless "--config=$work/settings.keys.json" \
	"--core=$pkg" "--project=$work/walk.chimeraProject" "--lua=$here/dump-controls.lua" ) > "$work/keys.log" 2>&1
shipped="$wb/default_keybinds.json"
if [ -n "${FRONTEND_BREAK:-}" ]; then
	python3 -c "import json, sys; d = json.load(open(sys.argv[1])); d['AllTrollers']['UZDoom Controller']['P1 Fire'] = 'F12'; json.dump(d, open(sys.argv[2], 'w'))" "$shipped" "$work/keys.broken.json"
	shipped="$work/keys.broken.json"
fi
if grep -q "^status=OK" "$work/keys.meta.txt" 2>/dev/null && python3 "$here/check-keybinds.py" "$work/keys.controls.json" "$shipped" "UZDoom Controller" > "$work/keys.txt" 2>&1; then
	report "gui:keybinds" PASS "$(cat "$work/keys.txt")"
else
	report "gui:keybinds" FAIL "$(head -1 "$work/keys.txt" 2>/dev/null) (build/frontend/keys.log)"
fi

if [ -z "$(find "$chimera_root/build" -maxdepth 2 -newer "$work/configured" \( -name 'config*.ini' -o -name 'Movies' -o -name 'Firmware' -o -name 'CoreCache' \) 2>/dev/null)" ]; then
	report "gui:writes-nothing" PASS "config, data home and logs all in build/frontend"
else
	report "gui:writes-nothing" FAIL "$(find "$chimera_root/build" -maxdepth 2 -newer "$work/configured" | head -3 | tr '\n' ' ')"
fi

echo
echo "$ok ok, $failed failed, $skipped skipped"
[ "$failed" -eq 0 ]
