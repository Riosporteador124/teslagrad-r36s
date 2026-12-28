#!/bin/bash
set -u
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P) || exit 2
cd -- "$root" || exit 2
source ./compat/portcompat.sh
portcompat_detect
[[ $(uname -m) == aarch64 ]] || { echo 'Este adaptador requiere AArch64.';exit 8; }
portcompat_load_control N
portcompat_detect
source ./game-env.sh
portcompat_controls "$root/gamecontrollerdb.txt"
portcompat_apply_backends
exec 9>/tmp/ports-android-display.lock
if command -v flock >/dev/null 2>&1; then flock -n 9 2>/dev/null || exit 3; fi
report="$root/reports/run-$(date -u +%Y%m%d-%H%M%S)-$$"
mkdir -p "$report" home || exit 2
exec >"$report/launcher.log" 2>&1
ulimit -c 0
portcompat_report
export HOME="$root/home" XDG_CONFIG_HOME="$root/home/.config" XDG_DATA_HOME="$root/home/.local/share"
export MALLOC_ARENA_MAX=2 ST_NATIVE_CONTROLS=1 ST_CURSOR=0 ST_CLICK_A=0 ST_FRAMES=0
export ST_VERBOSE=0 ST_LOGCAT=0 ST_JNILOG=0 ST_THREADLOG=0 ST_HEARTBEAT=0
export ST_STARTUP_TIMEOUT=180 ST_WATCHDOG=180
export PORT_FPS_HUD=0
unset PORTS_CAPTURE_DIR PORTS_CAPTURE_FRAMES PORTS_DIAG_CRASH PORTS_PERFORMANCE_METRICS
compatible=$(tr '\0' '\n' </proc/device-tree/compatible 2>/dev/null || true)
profile=firmware
case $PORTLANDIA_FIRMWARE in
 ArkOS|dArkOS|dArkOSRE|dArkOSEN)
  if [[ $compatible == *rockchip,rk3326* && $(uname -r) == 4.4.* && -c /dev/mali0 ]];then profile=r36;fi
 ;;
esac
gpu_dir= game= reader= guard= clock=0 memory=0
gpu_names='libMali.so libmali.so libEGL.so libEGL.so.1 libGLESv2.so libGLESv2.so.2 libGLESv1_CM.so.1 libgbm.so libgbm.so.1'
finish(){
 status=$?;trap - EXIT HUP INT TERM
 for pid in "$game" "$reader" "$guard";do
  [[ -n $pid ]] || continue
  kill -TERM "$pid" 2>/dev/null || true
  for tick in {1..20};do kill -0 "$pid" 2>/dev/null || break;sleep 0.1 2>/dev/null || sleep 1;done
  kill -KILL "$pid" 2>/dev/null || true
  wait "$pid" 2>/dev/null || true
 done
 unset LD_PRELOAD LD_LIBRARY_PATH
 if [[ $clock == 1 ]];then "${port_prefix}_frequency_stop" || true;fi
 if [[ $memory == 1 ]];then portcompat_memory_stop || true;fi
 if [[ -n $gpu_dir ]];then
  for name in $gpu_names;do rm -f -- "$gpu_dir/$name";done
  rmdir -- "$gpu_dir" 2>/dev/null || true
 fi
 portcompat_finish
 printf '%s\n' "$status" >"$report/exit-code"
 exit "$status"
}
trap finish EXIT
trap 'exit 143' HUP TERM
trap 'exit 130' INT
if [[ $profile == r36 ]];then
 gpu_dir=$(mktemp -d "$(portcompat_tmp_dir)/port-unity-gpu.XXXXXX") || exit 6
 for name in $gpu_names;do ln -s "$root/graphics/libMali.so" "$gpu_dir/$name" || exit 6;done
 export SDL_VIDEO_EGL_DRIVER="$root/graphics/libMali.so" SDL_VIDEO_GL_DRIVER="$root/graphics/libMali.so"
 export SDL_VIDEODRIVER=kmsdrm SDL_AUDIODRIVER=alsa
 export ALSA_CONFIG_DIR="$root/runtime/share/alsa" ALSA_CONFIG_PATH="$root/runtime/share/alsa/alsa.conf" ALSA_PLUGIN_DIR="$root/runtime/lib/alsa-lib"
 loader=("$root/runtime/ld-linux-aarch64.so.1" --library-path "$gpu_dir:$root/runtime/lib" --preload "$port_preload")
 if [[ -r compat/memory-session.sh ]];then
  source ./compat/memory-session.sh
  if portcompat_memory_start;then memory=1;else echo '[portcompat/memory] reserve unavailable; inspect firmware swap';fi
 fi
else
 export LD_PRELOAD="$port_preload${LD_PRELOAD:+:$LD_PRELOAD}"
 source "$root/compat/portlibs.sh" || exit 4
 portlibs_select "$root" "$root/unity6-gles3" || exit 4
 loader=("${PORTLIBS_PREFIX[@]}")
fi
portcompat_before_exec "$root/unity6-gles3" || true
if [[ -r frequency-policy.sh && ${PORTLANDIA_CLOCKS:-0} == 1 ]];then
 # Some firmware handoff hooks reset governors; apply the scoped profile last.
 source ./frequency-policy.sh
 "${port_prefix}_frequency_start" || true
 clock=1
fi
"${loader[@]}" ./unity6-gles3 "$root" >"$report/game.log" 2>&1 &
game=$!
if [[ $clock == 1 ]];then "${port_prefix}_frequency_guard" "$game" || true;fi
if [[ -x ./read-ahead ]];then
 PORTLANDIA_GAME_LOG="$report/game.log" ./read-ahead "$game" "$root" >"$report/read-ahead.log" 2>&1 &
 reader=$!
fi
if [[ -x ./memory-guard ]];then
 ./memory-guard "$game" "$root" >"$report/memory.log" 2>&1 &
 guard=$!
fi
wait "$game";result=$?;game=
exit "$result"
