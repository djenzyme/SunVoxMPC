# SunVox for the MPC

[SunVox](https://warmplace.ru/soft/sunvox/) 2.1.4d by Alexander Zolotov, the modular synthesizer with a tracker, full screen on a standalone Akai MPC
(MPC 3.11 Launchers enhancement), with touch, pads, buttons and a WAV recorder. SunVox itself is the original program, not changed: this repository holds
the launcher and the library that connects it to the MPC. Not connected with the author of SunVox or with Akai.

| MPC | |
| --- | --- |
| MPC Live III | built for it, and tested on one |
| MPC One (first generation) | tested, works; heavy projects can be too much for its processor |
| Other first-generation models (One+, Live, Live II, X, Key 61, Key 37) | same version as the MPC One, not tested |
| Other 64-bit models (XL, One Gen 2, Key 37 Gen 2) | not tested |
| Force | not supported |

Manual: [launcher/MANUAL.pdf](launcher/MANUAL.pdf). The same in short: [launcher/README.txt](launcher/README.txt). How it works, what was tested and what was learned: [HANDOFF.md](HANDOFF.md).

SunVox runs in a sandbox: it can only write to the card or drive it is installed on, and other drives are hidden from it.

## Building

Needs a Linux PC with clang and lld (no ARM tools), the SDL2 headers, `sunvox-2.1.4d.zip`, and an SDL2 for ARM64 with KMSDRM.

    ./build.sh <SDL2 include folder>
    python3 docs/make_manual.py      # only when the manual changes; needs reportlab
    ./package.sh <sunvox-2.1.4d.zip> <libSDL2-2.0.so.0 for ARM64> <SDL2 licence text> out

First-generation MPCs use `src/minisdl.c` instead of SDL2.

### Releases

GitHub Actions builds and checks the package on every push to `main` (`ci/build-release.sh`). To publish a new version, change `VERSION`, `RELEASE_NOTES.md` and the
version in `launcher/README.txt`, run `docs/make_manual.py`, and push it all together. Only a push that changes `VERSION` publishes a release.

## Licences

SunVox is freeware by Alexander Zolotov and is not in this repository. Our code: MIT (`LICENSE`). `src/scancodes_linux.h` is from SDL (zlib licence).
