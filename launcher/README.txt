SunVox for MPC, v1.0 (27 Dec 2026)
==================================
The manual with pictures is MANUAL.pdf in this folder.

SunVox 2.1.4d by Alexander Zolotov (warmplace.ru), full screen on a standalone MPC through the MPC 3.11 Launchers enhancement.
SunVox itself is the original program, not changed.

  MPC Live III             tested, works well
  MPC One (first gen.)     tested, works; heavy projects can be too much for its processor (see SOUND)
  Not tested               other first-generation models (One+, Live, Live II, X, Key 61, Key 37), MPC XL, One and Key 37 of the second generation
  Force                    not supported

INSTALL
  1. Copy the folders "Launchers" and "SunVox" to the top level of the SD card. If they exist already, merge them.
  2. MPC: Preferences > Enhancements > Enable Enhancements.
  3. SAVE YOUR MPC PROJECT, then open the mode menu, go to the last page, press SUNVOX. It takes a few seconds to start.

QUIT
  Hold STOP for 1 second (6 seconds to force it), or SunVox's menu (top left) > Exit. The MPC software comes back by itself.
  The open project, saved or not, is there again at the next start. Save it properly all the same.

CONTROLS
  Touch             as in SunVox for iPad, with multitouch. On-screen keyboard for names.
  Pads              notes, with velocity; pad 1 = C5.  - / +  change the octave.
                    Lights (Live III): every C is brightest, the black keys of a piano are dim. LIGHTS=0 in run.sh turns them off.
  PLAY              play / stop                PLAY START   play from the beginning
  STOP              stop (again: reset)        LOCATE       go to the beginning
  REC               edit mode on / off: pads then write notes into the pattern
  SHIFT + REC       record to a WAV file (see RECORDING)
  OVERDUB           record live, start / stop
  UNDO              undo                       SHIFT + UNDO redo
  STEP < >          cursor left / right        BAR << >>    page up / down
  Data wheel        cursor up / down           Press it     Enter
  ERASE             delete
  SHIFT             SunVox's Shift: hold it and drag from one module to another to connect them
  Live III:         LOAD, SAVE; LOOP = play pattern; step buttons 1-8 = octave of the screen keyboard, 9 copy, 10 paste, 11 cut, 12 select all,
                    13 mute, 14 solo, 15 bypass, 16 unmute all
  Older models:     BROWSE = load, SHIFT + BROWSE = save; cursor keys; COPY, DELETE
  MIDI keyboards (USB or DIN) and USB computer keyboards and mice can be plugged in at any time.

RECORDING
  SHIFT + REC starts, SHIFT + REC or a tap on the red box stops. If SunVox is silent it waits for the first sound: press SHIFT + REC, then
  PLAY START, and the file starts on the beat. If something is playing, it starts at once. Files: SunVox/Recordings/SunVox_001.wav and so
  on, 16-bit 44.1 kHz stereo, an exact copy of what SunVox plays. Quitting while recording finishes the file. Load them in the MPC's browser.

SCREEN
  Patterns, modules and the timeline (arrangement) are shown together; drag the bars between them to resize. For more room: Preferences >
  Timeline > Show timeline; without it, the button at the top right of the lower panel switches between modules and timeline.

FILES
  SunVox can only write to the card this folder is on. Other drives and the MPC's own storage are hidden from it. The MPC's Linux system
  enforces this. Temporary files are kept in memory. If the limit can't be set up, SunVox doesn't start and PROBLEM.txt here says why.

SOUND
  Outputs 1/2, 44.1 kHz. If it crackles: SunVox menu > Preferences > Audio > Buffer, choose 1024 or 2048. Leave the device as it is.
  Older MPCs with heavy projects: set LOFI=1 in run.sh.

IF SOMETHING IS WRONG
  Set LOGS=1 near the top of run.sh, start it again, and look in the "logs" folder here. Picture upside down: ROTATION=90.
  Reset SunVox's settings: delete the "home" folder here. Black screen that stays: hold the power button; nothing on the MPC is changed.

LICENCES
  SunVox is freeware and may be copied freely; see "licenses". Our library and script: MIT. SDL: zlib licence.
