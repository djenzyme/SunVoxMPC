#!/bin/bash
# Builds the libraries for the MPC with clang + lld on any PC (no ARM toolchain or ARM libraries needed): build.sh <SDL2 include dir>
set -e; cd "$(dirname "$0")"; SDL=${1:?SDL2 include dir}; mkdir -p build/arm64 build/arm32
F="-O2 -Wall -Wextra -Wno-unused-variable -fPIC -shared -nostdlib -fuse-ld=lld -fno-stack-protector -U_FORTIFY_SOURCE -isystem inc -isystem /usr/include/x86_64-linux-gnu -I$SDL -Wl,-z,noexecstack -Wl,-s"
A64="clang -target aarch64-linux-gnu -mcpu=cortex-a55 -mno-outline-atomics $F"
A32="clang -target arm-linux-gnueabihf -mcpu=cortex-a17 -mfpu=neon-vfpv4 -mfloat-abi=hard -marm -fno-unwind-tables -fno-exceptions -Wl,--hash-style=both $F"
$A64 -Wl,-soname,mpc-sunvox.so -o build/arm64/mpc-sunvox.so src/mpc-sunvox.c
$A32 -Wl,-soname,mpc-sunvox.so -o build/arm32/mpc-sunvox.so src/mpc-sunvox.c
$A32 -Wl,-soname,libSDL2-2.0.so.0 -o build/arm32/libSDL2-2.0.so.0 src/minisdl.c
# SunVox names these two for 32-bit but uses nothing from them
echo > build/empty.c
$A32 -Wl,-soname,libX11.so.6 -o build/arm32/libX11.so.6 build/empty.c
$A32 -Wl,-soname,libXrandr.so.2 -o build/arm32/libXrandr.so.2 build/empty.c; rm build/empty.c
