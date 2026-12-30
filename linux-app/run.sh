#!/bin/sh
# Starts the Linux build on a virtual 1280x720 display inside a detached container, jc2-run.
#   linux-app/run.sh /path/to/JustCause2.iso [game options...]
# Then:
#   printf 'start\nwait 1\na\n' > local/run/input.txt     play the scripted pad (input_script.cpp)
#   linux-app/shot.sh name                                 save local/run/shots/name.png
#   docker logs jc2-run                                  the game's log
#   docker stop jc2-run                                  quit
# JC2_NAME and JC2_RUN name another container and another folder in local/ for a second copy.
# The sound goes to a virtual output; RUN_RECORD=1 records it to local/run/sound.wav.
# The game reads its brightness measurement from targets that are used both as gamma and as plain
# 8-bit colour. With gamma targets kept as 16-bit linear the picture goes nearly black after a few
# seconds, so that option is off (the iPhone app's Metal driver has the same one).
# The films before the title screen are left out, as in the iPhone app; JC2_INTROS=1 shows them.
# JC2_OLDPACE=1 leaves the frame limiter as the original has it; tests/late_sleep.c makes sleeps late.
# JC2_OLDDELAY=1 leaves only the original's order of drawing and reading the controller.
# JC2_GPUMS=25 has it reckon with a GPU that takes 25 ms for a picture.
# JC2_ONESTRIP=1 turns the app's "Faster graphics" on, JC2_LONGGRAPPLE=1 its "Longer, faster grapple", JC2_DOUBLEAMMO=1 its "Double ammo", JC2_LOADLOG=1 the log of films and loading.
# JC2_WIDTH=1568 with SCREEN=1568x720 is the app's "Widescreen" (add --ui.window_width=1568 --gpu.xenos.present_letterbox=false).
# JC2_VIEW=1.2 is the app's "Wider" view, 1.4 its "Widest"; JC2_FASTSPRINT=1, JC2_FASTPARACHUTE=1, JC2_PICKUPLIGHTS=1 and JC2_FREETETHER=1
# turn on the switches of those names, and so do JC2_SHARPSTEERING=1 and JC2_TARGETLIGHTS=1. JC2_MINIMAP=1 is the app's large minimap,
# JC2_MINIMAPLEFT=106 where it begins (106 on a 2868x1320 screen at 1568 wide, 18 at 1280).
# JC2_PROBE=1 logs where in a frame the controller is read (latency_probe.cpp, tests/latency.py).
set -eu
project=$(cd "$(dirname "$0")/.." && pwd)
iso=$(realpath "$1")
shift
name=${JC2_NAME:-jc2-run}
run=${JC2_RUN:-run}
mkdir -p "$project/local/$run/shots"
rm -f "$project/local/$run/input.txt"
docker rm -f "$name" >/dev/null 2>&1 || true
exec docker run -d --init --name "$name" --user "$(id -u):$(id -g)" --device /dev/dri/renderD128 \
  --memory 8g --cpus 6 --cpu-shares 256 --shm-size 2g --ulimit core=0 --cap-add SYS_PTRACE \
  -v "$project/local:/work" -v "$iso:/disc/jc2.iso:ro" -w /work/$run \
  -e HOME=/tmp -e XDG_RUNTIME_DIR=/tmp/xdg -e SDL_AUDIO_DRIVER=pulseaudio -e DISPLAY=:9 -e JC2_INPUT=/work/$run/input.txt \
  -e MESA_VK_WSI_DEBUG=sw -e RUN_RECORD="${RUN_RECORD:-0}" -e JC2_INTROS="${JC2_INTROS:-0}" -e JC2_PROBE="${JC2_PROBE:-0}" -e JC2_LOADLOG="${JC2_LOADLOG:-0}" -e JC2_ONESTRIP="${JC2_ONESTRIP:-0}" -e JC2_OLDPACE="${JC2_OLDPACE:-0}" ${JC2_GPUMS:+-e JC2_GPUMS="$JC2_GPUMS"} -e JC2_OLDDELAY="${JC2_OLDDELAY:-0}" -e JC2_LONGGRAPPLE="${JC2_LONGGRAPPLE:-0}" -e JC2_DOUBLEAMMO="${JC2_DOUBLEAMMO:-0}" -e JC2_VIEW="${JC2_VIEW:-1}" -e JC2_FASTSPRINT="${JC2_FASTSPRINT:-0}" -e JC2_FASTPARACHUTE="${JC2_FASTPARACHUTE:-0}" -e JC2_PICKUPLIGHTS="${JC2_PICKUPLIGHTS:-0}" -e JC2_SHARPSTEERING="${JC2_SHARPSTEERING:-0}" -e JC2_FREETETHER="${JC2_FREETETHER:-0}" -e JC2_TARGETLIGHTS="${JC2_TARGETLIGHTS:-0}" -e JC2_MINIMAP="${JC2_MINIMAP:-0}" -e JC2_MINIMAPLEFT="${JC2_MINIMAPLEFT:-18}" -e JC2_WIDTH="${JC2_WIDTH:-0}" -e SCREEN="${SCREEN:-1280x720}" -e LAUNCH="${LAUNCH:-}" \
  jc2-linux sh -c '
    mkdir -m 700 /tmp/xdg
    Xvfb :9 -screen 0 "${SCREEN}x24" >/dev/null 2>&1 &
    pulseaudio -n --exit-idle-time=-1 --daemonize=yes \
      -L "module-null-sink sink_name=out" -L "module-native-protocol-unix" >/dev/null 2>&1
    sleep 1
    [ "$RUN_RECORD" = 1 ] && parec -d out.monitor --file-format=wav sound.wav &
    exec nice -n 10 $LAUNCH /work/build-linux/jc2 --app.root=. --title.game_root=/disc/jc2.iso \
      --hid.shared_pads=true --kernel.headless=true \
      --gpu.xenos.gamma_render_target_as_unorm16=false "$@"' sh "$@"
