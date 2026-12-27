# SunVoxMPC handoff: SunVox on the MPC Live III and MPC One (27 Dec 2026, v1.0)

The unmodified SunVox 2.1.4d (freeware) as an MPC 3.11 launcher, for 64-bit and first-generation 32-bit MPCs.

Repository: https://github.com/djenzyme/SunVoxMPC (branch `main`, public). Release: https://github.com/djenzyme/SunVoxMPC/releases/tag/v1.0.

## Status at a glance

| Item | Status |
| --- | --- |
| Live III: picture, touch, sound, quit | WORKING (user, v0.2) |
| Live III: timeline shown, heavy projects ("Projects that the Raspberry Pi struggles with are playing fine") | WORKING (user, v0.3) |
| Live III: WAV recorder | WORKING (user, v0.4) |
| MPC One (first generation) | WORKING "within limits" (user, v0.4): some demos are too much for the CPU; not a screen problem |
| `LOFI=1` on the MPC One | Not tried; off by default, the user's choice for now |
| v1.0 | RELEASED 27 Dec. Same program files as v0.4 (byte for byte). Changed: manual, texts, first-generation MPCs no longer always write logs |
| Sampling from the inputs, MIDI clock, USB mouse and computer keyboard, other models | Not confirmed. Force not supported |

| File | What it does |
| --- | --- |
| `src/mpc-sunvox.c` | LD_PRELOAD library for both chips: 1280x800 window turned by 270, touch, mouse, buttons to SunVox shortcuts, pads and other MIDI merged into one port "Pads and MIDI", lights, STOP to quit, WAV recorder, file browser kept on the card, sound thread at FIFO 35 |
| `src/minisdl.c` | Gen 1 only: a small SDL2 replacement on DRM dumb buffers (or /dev/fb0) and evdev, so no GPU driver is needed. `scancodes_linux.h` is SDL's |
| `src/alsa_min.h`, `inc/` | The few ALSA declarations and header overrides needed to cross-compile without ARM headers |
| `build.sh <SDL2 include dir>` | Builds both chips with clang + lld on a PC |
| `launcher/run.sh` | Settings, checks, sandbox, stops and restarts the MPC software |
| `docs/make_manual.py` | Makes `launcher/MANUAL.pdf` (reportlab) |
| `package.sh` | Puts the release folder together |
| `VERSION`, `RELEASE_NOTES.md` | For the release |
| `test/` | `run.sh` (Xvfb 800x1280), `fakeseq.c` (pretend MPC MIDI), `steps.h` (timed touches and buttons; `-DTEST`). Paths are from the Claude workspace |

Live III uses the SDL 2.32.10 (KMSDRM) from ProTrackerMPC v1.0. The existing mpc-exit-button is not used: its three-finger exit would clash with chords.

## Tested here
Real x86-64 SunVox with these libraries: picture, touch, pads writing notes with velocity, PLAY START, STOP, REC, SAVE, on-screen keyboard, quit and session restore.
The whole `run.sh` under a real systemd 255 with a second drive attached: sandbox, hidden drive, read-only system, service restarted after quit and after a failed start.
ARM files: every SDL function present, structure sizes checked at compile time; run by the user on both MPCs.

## Recorder (v0.4)
The sound thread copies each block that ALSA accepted into a 4 MB ring; another thread writes the file, so a slow card can't disturb the sound. The WAV header is
refreshed every 5 s. Checked against the raw output with ALSA's `file` plug-in: identical, sample for sample. SHIFT + REC no longer reaches SunVox as Shift + Space.

## Learned
- `SDL_GetTicks` starts again from zero in `SDL_Quit`. The force-quit timer then fired at once and could kill SunVox before files were finished (v0.1 to v0.3). Our library has its own clock now.
- `show_timeline` is Auto by default, which hides the timeline and its resize bar at 1280x800. `run.sh` sets it once (marker `home/.layout-v0.3`).
- v0.1 black screen: our `opendir` filter also caught SDL looking in `/dev/dri` ("kmsdrm not available"). It now applies only to calls from SunVox itself. The test had used `minisdl`, so it never ran SDL's own display code.
- Without a display SunVox keeps running without a window and saves tiny panel sizes (`hdiv1_y 64`). Now it ends with status 3 and `run.sh` writes PROBLEM.txt.
- SunVox deletes its sound settings after a failed sound start; `run.sh` puts them back.
- It exits by itself when no sound device opens.
- `midi_kbd` holds the ALSA port name only. SIGTERM saves the session (`SunVox/.sunvox_prev_session.sunvox`), and `auto_session_restore 1` loads it.
- `: > file` in a script ends sh when the redirection fails; use `touch`.

## GitHub Actions (27 Dec)

| File | What it does |
| --- | --- |
| `.github/workflows/build.yml` | Every push to `main` builds and checks the package (kept as the artifact `SunVox-MPC`). Only a push that changes `VERSION` to a version without a release publishes one (v0.x: pre-release). A manual run only builds |
| `ci/build-release.sh <output dir>` | Downloads SunVox and SDL2, runs `build.sh` and `package.sh`, checks the files and makes the zip. `SUNVOX_ZIP` and `PT_ZIP` use local files instead of the downloads |

First run on GitHub: passed, publishing skipped as intended; program files identical to v1.0. **The publishing step itself has not run yet.**

New version, all in one push:
1. Change `VERSION` (like `v1.1`), the version in the first line of `launcher/README.txt`, and `RELEASE_NOTES.md`.
2. Run `python3 docs/make_manual.py`. The build stops if the manual or the README is for another version.

Downloads, all pinned:
- SunVox from https://warmplace.ru/soft/sunvox/sunvox-2.1.4d.zip (SHA-256 in the script). When Alexander Zolotov replaces it with a newer version, the build may fail until `SUNVOX_URL` and
  `SUNVOX_SHA` are changed; `package.sh` and the texts name 2.1.4d too.
- SDL 2.32.10 for ARM64 from the ProTrackerMPC v1.0 release: keep that release online. Headers from SDL's tag `release-2.32.10`.

## Later
- MPC One: try `LOFI=1` with the demos that struggle, and perhaps make it the default there; `no_scopes` and `no_levels` in `sunvox_config.ini` save a little more. One card used in both MPCs shares `home/`.
- The tile (`launcher/button.png`) was supplied by the user and looks like SunVox's logo. The user chose to publish with it (27 Dec): already used on their Raspberry Pi build. Whether Alexander Zolotov was asked is not recorded.
- Q-Links as MIDI controllers (they need the panel handshake to be relative; now only logged). Gen 1 lights.
