#!/bin/sh
# SunVox launcher for the MPC Live III and first-generation MPCs (MPC 3.11+, Launchers enhancement on).
# Stops the MPC software, runs SunVox full screen, and brings the MPC software back when it closes.
# SAVE YOUR MPC PROJECT FIRST: stopping the MPC software discards unsaved changes.
#
# Record what SunVox plays: SHIFT + REC, and again to stop. WAV files in SunVox/Recordings.
# Quit: hold STOP for 1 s (6 s to force it), or SunVox's own menu > Exit. The open project comes back at the next start.
#
# On the SD card:
#   Launchers/SunVox/   this folder; home/.config/SunVox/ holds SunVox's own settings (delete home/ to reset them)
#   SunVox/             your projects, and SunVox's examples, instruments, effects and curves
#
# SunVox can only write to the card (or drive) that this folder is on, and the other drives are hidden from it.
# The MPC's system does this, not SunVox. If it can't be set up, SunVox does not start, and PROBLEM.txt here says why.

# ---- settings -----------------------------------------------------------------------------------
ROTATION=270        # 270 = landscape the right way up on the MPC Live III
PAD_BASE=60         # MIDI note of pad 1 (60 = C5 in SunVox); the - and + buttons change the octave
LOFI=0              # older (32-bit) MPCs only: 1 = SunVox's lighter 16-bit sound engine, for heavy projects
LIGHTS=1            # pad and button lights (Live III only)
REALTIME=1          # 1 = sound gets priority over the picture
EXIT_HOLD_MS=1000
LOGS=0              # 1 = write logs/ in this folder (troubleshooting); 0 = no logs, to spare the SD card
# -------------------------------------------------------------------------------------------------

D="${AZ0X_SCRIPT_SRCDIR:-$(pwd)}"
D="$(cd "$D" && pwd -P)" || exit 1
CARD="$(dirname "$(dirname "$D")")"
P="$CARD/SunVox"
T=/tmp/sunvox
LOCK=/tmp/sunvox.lock
UNIT=sunvox-mpc

mkdir "$LOCK" 2>/dev/null || exit 0
if [ "$LOGS" = 1 ] && mkdir -p "$D/logs" 2>/dev/null; then
	LOG="$D/logs/launch.txt"; APPLOG="$D/logs/sunvox.txt"
	: > "$LOG"
else
	LOG=/dev/null; APPLOG=/dev/null
fi
exec >> "$LOG" 2>&1
echo "SunVox launch $(date), $(uname -m), card $CARD"

STOPPED=0
finish() {
	trap - EXIT
	systemctl stop $UNIT 2>/dev/null
	cd /
	rm -rf "$T"
	sync
	if [ "$STOPPED" = 1 ]; then echo "restarting MPC software"; systemctl start acvs; fi
	rmdir "$LOCK"
}
trap finish EXIT
trap 'exit 1' INT TERM HUP
problem() {
	echo "PROBLEM: $1"
	{ echo "SunVox did not start ($(date)). The MPC software was not stopped."; echo "$1"; [ -f "$T/check.log" ] && cat "$T/check.log"; } > "$D/PROBLEM.txt"
	exit 1
}
rm -f "$D/PROBLEM.txt"

# the card is mounted noexec: run from RAM
rm -rf "$T"
mkdir -p "$T" "$P/Recordings" "$D/home/.config/SunVox" || problem "The card can't be written to."
GEN1=0
case "$(uname -m)" in
aarch64)
	if [ -e /lib/ld-linux-aarch64.so.1 ]; then A=arm64; else A=arm32; fi ;;
*) A=arm32 ;;
esac
APP=sunvox
if [ $A = arm32 ]; then GEN1=1; LIGHTS=0; [ "$LOFI" = 1 ] && APP=sunvox_lofi; fi
cp "$D/$A/"* "$T/" && mv "$T/$APP" "$T/app" || problem "Files are missing from the launcher folder. Copy it to the card again."
chmod 755 "$T"/*

# the first sound card with an output; how many inputs it has (ALSA would average all 26 of the Live III, so only the first two are used)
SND=$(awk -F'[-:]' '/playback/ { print $1 + 0 "," $2 + 0; exit }' /proc/asound/pcm 2>/dev/null)
SND=${SND:-0,0}
INPUTS=$(awk '/^Capture:/ { c = 1 } c && /Channels:/ { print $2; exit }' "/proc/asound/card${SND%,*}/stream0" 2>/dev/null)
FORMAT=$(awk '/^Capture:/ { c = 1 } c && /Format:/ { print $2; exit }' "/proc/asound/card${SND%,*}/stream0" 2>/dev/null)
echo "sound card $SND, inputs ${INPUTS:-unknown} ${FORMAT:-}"
if [ "${INPUTS:-0}" -gt 2 ]; then
	CAPTURE="{ pcm { type route slave { pcm \"hw:$SND\" format ${FORMAT:-S32_LE} channels $INPUTS } ttable { 0.0 1 1.1 1 } } rate 44100 }"
else
	CAPTURE="{ pcm \"hw:$SND\" rate 44100 }"
fi
cat > "$T/asound.conf" <<-EOF
	pcm.mpc_out { type plug slave { pcm "hw:$SND" rate 44100 } }
	pcm.mpc_in { type plug slave $CAPTURE }
	pcm.!default { type asym playback.pcm "mpc_out" capture.pcm "mpc_in" }
	ctl.!default { type hw card ${SND%,*} }
EOF

# SunVox's settings: made once, then SunVox keeps them itself
INI="$D/home/.config/SunVox/sunvox_config.ini"
if [ ! -s "$INI" ]; then
	printf '%s\n' 'width 1280' 'height 800' touchcontrol show_virt_kbd 'ppi 200' 'midi_kbd "Pads and MIDI"' 'auto_session_restore 1' > "$INI"
fi
# the size is always the whole screen
sed -i '/^width /d; /^height /d' "$INI"; printf '%s\n' 'width 1280' 'height 800' >> "$INI"
# left behind by v0.1, which ran without a picture: panels squashed to nothing
grep -q '^hdiv1_y 64$' "$INI" && sed -i '/^hdiv1_y /d; /^vdiv1_x /d' "$INI"
# once: patterns, modules and timeline together, as on a tablet (SunVox's own "Auto" hides the timeline on this screen); later changes are kept
if [ ! -f "$D/home/.layout-v0.3" ]; then
	sed -i '/^show_timeline/d; /^hdiv[12]_y /d' "$INI"; printf '%s\n' 'show_timeline 1' 'hdiv1_y 340' 'hdiv2_y 580' >> "$INI"
	: > "$D/home/.layout-v0.3"
fi
# a bar that was left below the edge of the screen
awk '/^hdiv2_y / && $2 > 752 { exit 1 }' "$INI" || sed -i 's/^hdiv2_y .*/hdiv2_y 580/' "$INI"
# SunVox deletes its sound settings when the sound could not be opened once: put them back
if ! grep -q '^audiodevice ' "$INI"; then
	sed -i '/^audiodriver/d; /^audiodevice/d; /^frequency/d; /^buffer/d' "$INI"
	printf '%s\n' 'audiodriver alsa' "audiodevice plughw:$SND" 'audiodevice_in mpc_in' 'frequency 44100' 'buffer 512' >> "$INI"
fi

# start.sh runs inside the sandbox. "check": can everything be loaded, is the card writable, is the rest not?
cat > "$T/start.sh" <<-'EOF'
	#!/bin/sh
	T=/tmp/sunvox
	export LD_LIBRARY_PATH="$T"
	[ -f /usr/share/alsa/alsa.conf ] && export ALSA_CONFIG_PATH="/usr/share/alsa/alsa.conf:$T/asound.conf"
	if [ "$1" = check ]; then
		R="$MPC_HOME/.check"
		{
			if touch /usr/.sunvox-check 2>/dev/null; then rm -f /usr/.sunvox-check; echo "BAD: the system can be written to"; fi
			n=$(ls -A /media 2>/dev/null | wc -l)
			[ "$n" -le 1 ] || echo "BAD: other drives are visible"
			for l in /lib/ld-linux-aarch64.so.1 /lib/ld-linux-armhf.so.3; do
				[ -e "$l" ] && "$l" --list "$T/app" > /tmp/list 2>&1 && l=ok && break
			done
			cat /tmp/list
			[ "$l" = ok ] || echo "BAD: SunVox can't be loaded"
			grep "not found" /tmp/list | sed 's/^/BAD: /'
			echo done
		} > "$R" 2>&1
		exit 0
	fi
	cd "$MPC_CARD/SunVox" || exit 1
	export HOME="$MPC_HOME" LD_PRELOAD="$T/mpc-sunvox.so"
	[ -n "$SDL_VIDEODRIVER" ] || export SDL_VIDEODRIVER=kmsdrm
	# the four fast cores of the Live III
	export MESA_SHADER_CACHE_DIR=/tmp/shaders   # in memory, not on the card
	FAST=
	if [ "$(cat /sys/devices/system/cpu/cpu4/cpu_capacity 2>/dev/null)" = 1024 ] && command -v taskset > /dev/null; then FAST="taskset f0"; fi
	$FAST "$T/app"
	[ $? != 3 ] || echo "SunVox could not open the display. Please look in logs/sunvox.txt for NO PICTURE." > "$MPC_HOME/../PROBLEM.txt"
EOF

# The sandbox: the whole system read-only, all drives hidden, then only this card put back. /tmp is a private one in RAM.
sandboxed() { # name, output file, argument of start.sh
	name=$1; out=$2; arg=$3
	set -- --quiet --collect --unit=$name --property=ProtectSystem=strict --property=TemporaryFileSystem=/tmp
	for h in /media /data /nvme /mnt /home /root /srv /run/media; do
		[ -d $h ] && [ "$h" != "$CARD" ] && set -- "$@" --property=TemporaryFileSystem=$h:ro
	done
	set -- "$@" "--property=BindReadOnlyPaths=$T" "--property=BindPaths=\"$CARD\"" --property=Nice=-10 \
		"--property=StandardOutput=append:$out" "--property=StandardError=append:$out" \
		"--setenv=MPC_CARD=$CARD" "--setenv=MPC_HOME=$D/home" "--setenv=MPC_RECORDINGS=$P/Recordings" --setenv=MPC_ROTATION=$ROTATION --setenv=MPC_PAD_BASE=$PAD_BASE \
		--setenv=MPC_EXIT_HOLD_MS=$EXIT_HOLD_MS --setenv=MPC_LIGHTS=$LIGHTS --setenv=MPC_REALTIME=$REALTIME --setenv=MPC_GEN1=$GEN1 --setenv=MPC_LOG=$LOGS
	systemd-run "$@" /bin/sh $T/start.sh $arg
}

# try it out while the MPC software is still running: if anything is wrong, nothing has been stopped
rm -f "$D/home/.check"
sandboxed $UNIT-check /dev/null check
n=0
while [ $n -lt 10 ] && ! grep -q '^done$' "$D/home/.check" 2>/dev/null; do sleep 1; n=$((n + 1)); done
cp "$D/home/.check" "$T/check.log" 2>/dev/null; rm -f "$D/home/.check"
[ -f "$T/check.log" ] || problem "The sandbox that limits SunVox to this card could not be set up."
cat "$T/check.log"
grep -q '^done$' "$T/check.log" || problem "The check did not finish."
grep -q '^BAD' "$T/check.log" && problem "The check before the start found a problem:"

sync
STOPPED=1
systemctl stop acvs
sleep 1
[ $GEN1 = 1 ] && command -v az0x-splashctl > /dev/null && az0x-splashctl drop-display
sandboxed $UNIT "$APPLOG" run || echo "systemd-run failed"
sleep 1
while systemctl is-active --quiet $UNIT; do sleep 1; done
echo "SunVox ended"
