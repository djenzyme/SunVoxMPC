#!/bin/bash
# Puts the launcher together: package.sh <sunvox-2.1.4d.zip from warmplace.ru> <SDL2 for ARM64: libSDL2-2.0.so.0> <SDL2 licence> <output dir>
# Run build.sh first. The ARM64 SDL2 must be built with KMSDRM (SDL 2.32.10 from ProTrackerMPC is used).
set -euo pipefail
Z=$(realpath "$1"); SDL=$(realpath "$2"); LIC=$(realpath "$3"); O=$(realpath -m "$4"); cd "$(dirname "$0")"
[ ! -e "$O/Launchers" ] || { echo "$O is not empty"; exit 1; }
W=$(mktemp -d); unzip -q "$Z" -d "$W"; S=$W/sunvox; L=$O/Launchers/SunVox
mkdir -p "$L"/{arm64,arm32,licenses} "$O/SunVox"
cp launcher/* "$L/"; cp LICENSE "$L/licenses/MIT - mpc-sunvox and launcher.txt"; cp "$S"/docs/license/* "$L/licenses/"; cp "$LIC" "$L/licenses/SDL2.txt"
cp "$S/sunvox/linux_arm64/sunvox" build/arm64/mpc-sunvox.so "$L/arm64/"; cp "$SDL" "$L/arm64/libSDL2-2.0.so.0"
cp "$S"/sunvox/linux_arm/{sunvox,sunvox_lofi} build/arm32/* "$L/arm32/"
cp -r "$S"/{examples,instruments,effects,curves} "$O/SunVox/"
echo "done: $O"
