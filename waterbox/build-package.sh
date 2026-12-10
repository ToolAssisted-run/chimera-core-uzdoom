#!/usr/bin/env bash
# Builds the core's package, uzdoom.chimeraCore: core.wbx (build-core.sh
# guest), the declarations (gen-declaration.py's, checked up to date), the
# engine's data as the package's assets (uzdoom.pk3 and game_support.pk3,
# mounted in the machine as /uzdoom.pk3 and /game_support.pk3), the language
# tables, and the licences (miniBox's package-licenses.py).
#
# Usage: ./build-package.sh [-m <miniBox>] [-r <chimera checkout>] [-o <out dir>] [-j N]
#   -r   install into <chimera>/build/Cores (and take its miniBox)
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
mb="${MINIBOX_DIR:-}"
chimera_root=""
out=""
jobs=16
while getopts "m:r:o:j:" opt; do
	case "$opt" in
		m) mb="$OPTARG" ;;
		r) chimera_root="$OPTARG" ;;
		o) out="$OPTARG" ;;
		j) jobs="$OPTARG" ;;
		*) exit 2 ;;
	esac
done
if [ -n "$chimera_root" ]; then
	chimera_root="$(cd "$chimera_root" && pwd)"
	[ -n "$mb" ] || mb="$chimera_root/extern/chimera-common-minibox"
	[ -n "$out" ] || out="$chimera_root/build/Cores"
fi
[ -n "$mb" ] || { echo "build-package: pass -m <miniBox> or -r <chimera checkout>" >&2; exit 2; }
mb="$(cd "$mb" && pwd)"
[ -n "$out" ] || out="$root/build/package"

python3 "$here/gen-declaration.py" --check
bash "$here/build-core.sh" guest -m "$mb" -j "$jobs" > "$root/build/package-core.log" 2>&1 || {
	tail -20 "$root/build/package-core.log" >&2; echo "build-package: the guest build failed (build/package-core.log)" >&2; exit 1; }

staging="$root/build/package-staging"
rm -rf "$staging"
mkdir -p "$staging/assets"
cp "$root/build/guest/core.wbx" "$staging/core.wbx"
cp "$here/waterbox.config" "$here/default_keybinds.json" "$here/file_slots.json" "$staging/"
cp -r "$here/languages" "$staging/languages"
cp "$root/build/guest-cmake/uzdoom.pk3" "$root/build/guest-cmake/game_support.pk3" "$staging/assets/"
python3 "$mb/source/guest/package-licenses.py" "$root" "$staging"
# the core's own windows: Export Save Data, from the exports the core has (Chimera issue 610)
python3 "$mb/source/guest/windows/add-windows.py" "$staging"

core_version="${CORE_VERSION:-}"
if [ -z "$core_version" ]; then
	if commit="$(git -C "$root" rev-parse --short=12 HEAD 2>/dev/null)"; then
		git -C "$root" diff --quiet --ignore-submodules=dirty HEAD 2>/dev/null || commit="$commit-dirty"
		core_version="$commit+local"
	else
		core_version="unversioned+local"
	fi
fi
core_version_date="$(TZ=UTC git -C "$root" log -1 --date=format-local:%Y-%m-%dT%H:%M:%SZ --format=%cd HEAD 2>/dev/null || true)"
python3 - "$staging/waterbox.config" "$core_version" "$core_version_date" <<'PYVER'
import json, sys
path, version, date = sys.argv[1], sys.argv[2], sys.argv[3]
cfg = json.load(open(path))
cfg["version"] = version
if date:
    cfg["versionDate"] = date
with open(path, "w") as f:
    json.dump(cfg, f, indent=2, ensure_ascii=False)
    f.write("\n")
PYVER

python3 - "$staging/build.json" "$root" "$mb" "$core_version" <<'PYPROV'
import json, subprocess, sys
path, root, mb, version = sys.argv[1:5]
def run(*args, default="unknown"):
    try:
        return subprocess.run(list(args), capture_output=True, text=True, check=True).stdout.strip()
    except Exception:
        return default
json.dump({
    "version": version,
    "source": {"commit": run("git", "-C", root, "rev-parse", "HEAD"), "dirty": "-dirty" in version},
    "toolchain": {"compiler": run("gcc", "-dumpfullversion"), "target": run("uname", "-m") + "-linux-musl"},
    "guestKit": {"name": "miniBox", "commit": run("git", "-C", mb, "rev-parse", "--short=12", "HEAD")},
    "upstream": {"name": "UZDoom", "pin": run("git", "-C", root + "/extern/uzdoom", "rev-parse", "HEAD")},
}, open(path, "w"), indent=2, sort_keys=True)
PYPROV

mkdir -p "$out"
zip_path="$out/uzdoom.chimeraCore"
rm -f "$zip_path"
# deterministic packaging: sorted entries, fixed time and permissions, pinned
# compression - the package's SHA-1 is the core's identity (movies cite it)
python3 - "$staging" "$zip_path" <<'PYEOF'
import hashlib, os, sys, tempfile, zipfile
staging, zip_path = sys.argv[1], sys.argv[2]
FIXED_DATE = (1980, 1, 1, 0, 0, 0)
def write_package(path):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for root, dirs, files in os.walk(staging):
            dirs.sort()
            for name in sorted(files):
                full = os.path.join(root, name)
                info = zipfile.ZipInfo(os.path.relpath(full, staging), date_time=FIXED_DATE)
                info.compress_type = zipfile.ZIP_DEFLATED
                info.create_system = 3
                info.external_attr = 0o644 << 16
                with open(full, "rb") as f:
                    z.writestr(info, f.read())
write_package(zip_path)
with tempfile.NamedTemporaryFile(suffix=".zip") as tmp:
    write_package(tmp.name)
    again = hashlib.sha1(open(tmp.name, "rb").read()).hexdigest()
first = hashlib.sha1(open(zip_path, "rb").read()).hexdigest()
if first != again:
    sys.exit(f"packaging is not deterministic: {first} then {again}")
print(f"package sha1 {first}")
PYEOF
if [ -n "$chimera_root" ]; then
	for cache in "$chimera_root"/build/CoreCache/uzdoom-*; do
		[ -d "$cache" ] && rm -rf "$cache" || true
	done
fi
echo "packaged -> $zip_path"
