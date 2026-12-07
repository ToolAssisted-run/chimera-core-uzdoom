#!/bin/sh
# Fetches Freedoom 0.13.0 (BSD-3-Clause, free to give CI) into build/deps and
# unpacks freedoom2.wad, the gates' game. Pinned by SHA-256.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
deps="${CHIMERA_DEPS_DIR:-$root/build/deps}"
zip="$deps/freedoom-0.13.0.zip"
sha256="3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59"
mkdir -p "$deps"
if [ ! -f "$zip" ]; then
	curl -fL --retry 3 -o "$zip.part" https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip
	mv "$zip.part" "$zip"
fi
echo "$sha256  $zip" | sha256sum -c - > /dev/null || { echo "fetch-freedoom: not the pinned release" >&2; exit 1; }
[ -f "$deps/freedoom2.wad" ] || python3 -c "import sys, zipfile; z = zipfile.ZipFile(sys.argv[1]); open(sys.argv[2], 'wb').write(z.read('freedoom-0.13.0/freedoom2.wad'))" "$zip" "$deps/freedoom2.wad"
echo "$deps/freedoom2.wad"
