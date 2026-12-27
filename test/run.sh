#!/bin/bash
# run.sh <name> <seconds> <steps file> [shot times...]   real x86 SunVox + our library + pretend MPC, portrait 800x1280
T=/home/claude/svmpc/test; n=$1; secs=$2; steps=$3; shift 3
export DISPLAY=:9 ; pgrep -f 'Xvfb :9' >/dev/null || { Xvfb :9 -screen 0 800x1280x24 >/dev/null 2>&1 & sleep 1.5; }
C=${CARD:-/tmp/card}; mkdir -p $C/SunVox $C/home/.config/SunVox /tmp/shots
[ -f $C/home/.config/SunVox/sunvox_config.ini ] || cp ${CFG:-$T/cfg.ini} $C/home/.config/SunVox/sunvox_config.ini
cd $C/SunVox
unset XDG_CONFIG_HOME; HOME=$C/home SDL_VIDEODRIVER=x11 MPC_LOG=1 MPC_TEST=$steps FAKEPANEL=$FP LD_PRELOAD="$T/pc.so $T/fakeseq.so" timeout -s KILL $secs ${BIN:-/home/claude/sv/sunvox/sunvox/linux_x86_64/sunvox} "$@" > /tmp/shots/$n.log 2>&1 &
P=$!; s=0
for t in $SHOTS; do sleep $(echo "$t-$s"|bc); s=$t; ffmpeg -v error -y -f x11grab -video_size 800x1280 -i :9 -frames:v 1 -vf transpose=1 /tmp/shots/$n-$t.png; done
wait $P; echo "exit $?"
