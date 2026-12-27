#!/bin/bash
# Makes the release zip on GitHub Actions (or any x86-64 Ubuntu 24.04): ci/build-release.sh <output dir>
# Fetches SunVox and SDL2, runs build.sh and package.sh, checks the result. SUNVOX_ZIP and PT_ZIP use local files instead of downloading.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=$(realpath -m "${1:?output dir}"); VERSION=$(tr -d ' \r\n' < VERSION); W=$(mktemp -d); mkdir -p "$OUT"
fail() { echo "FAIL: $*"; exit 1; }
fetch() { # url, sha-256, file
	curl -fsSL --retry 3 --connect-timeout 30 -o "$3" "$1" || fail "could not download $1"
	echo "$2  $3" | sha256sum -c --quiet || fail "$1 is not the expected file"
}
# The original SunVox. The author's site keeps only the current version at this kind of address: a new SunVox needs a new address and checksum.
SUNVOX_URL=https://warmplace.ru/soft/sunvox/sunvox-2.1.4d.zip
SUNVOX_SHA=acd94ae4acd6ab60bee1f5ba117082cd2ea51f7e87871f1776d11cfd24a59880
# SDL 2.32.10 for ARM64 with KMSDRM, the same file as in SunVox for MPC v1.0
PT_URL=https://github.com/djenzyme/ProTrackerMPC/releases/download/v1.0/ProTracker-MPC-Live-III-v1.0.zip
SDL_SHA=d26507a1fc89be40bd36b93a65fb3170b6f5fca7b9618f162ec20a6bd54a87f2

echo "=== check the version $VERSION"
[[ $VERSION =~ ^v[0-9]+(\.[0-9]+)+$ ]] || fail "VERSION should look like v1.1"
pdftotext -l 1 launcher/MANUAL.pdf - | grep -qwF "SunVox for MPC $VERSION" || fail "MANUAL.pdf is for another version: run docs/make_manual.py"
head -1 launcher/README.txt | grep -qwF "$VERSION" || fail "launcher/README.txt is for another version"

echo "=== download"
if [ -n "${SUNVOX_ZIP:-}" ]; then cp "$SUNVOX_ZIP" "$W/sunvox.zip"; else fetch "$SUNVOX_URL" "$SUNVOX_SHA" "$W/sunvox.zip"; fi
if [ -n "${PT_ZIP:-}" ]; then cp "$PT_ZIP" "$W/pt.zip"; else curl -fsSL --retry 3 -o "$W/pt.zip" "$PT_URL" || fail "could not download $PT_URL"; fi
unzip -q "$W/pt.zip" -d "$W/pt"; PT=$W/pt/Launchers/ProTracker
echo "$SDL_SHA  $PT/lib/libSDL2-2.0.so.0" | sha256sum -c --quiet || fail "not the expected SDL2"
git -c advice.detachedHead=false clone -q --depth 1 --branch release-2.32.10 https://github.com/libsdl-org/SDL "$W/SDL"

echo "=== build and package"
rm -rf build; ./build.sh "$W/SDL/include"
./package.sh "$W/sunvox.zip" "$PT/lib/libSDL2-2.0.so.0" "$PT/licenses/SDL2.txt" "$W/pkg"

echo "=== check the package"
L=$W/pkg/Launchers/SunVox
sh -n "$L/run.sh"; python3 -m json.tool "$L/launcher.json" > /dev/null
cmp launcher/MANUAL.pdf "$L/MANUAL.pdf"
for f in sunvox mpc-sunvox.so libSDL2-2.0.so.0; do file "$L/arm64/$f" | grep -q 'ARM aarch64' || fail "arm64/$f"; done
for f in sunvox sunvox_lofi mpc-sunvox.so libSDL2-2.0.so.0 libX11.so.6 libXrandr.so.2; do file "$L/arm32/$f" | grep -q '32-bit LSB.*ARM' || fail "arm32/$f"; done
for d in examples instruments effects curves; do [ -n "$(ls "$W/pkg/SunVox/$d")" ] || fail "SunVox/$d is empty"; done
chmod 755 "$L/run.sh" "$L"/arm*/sunvox*

ZIP=$OUT/SunVox-MPC-$VERSION.zip; rm -f "$ZIP"
(cd "$W/pkg" && zip -qrX "$ZIP" Launchers SunVox)
unzip -tq "$ZIP"; unzip -l "$ZIP" | grep MANUAL.pdf; sha256sum "$ZIP"
(cd "$L" && sha256sum arm64/* arm32/*)
rm -rf "$W"
