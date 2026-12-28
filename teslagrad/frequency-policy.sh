_PC_TMPDIR=/tmp; [[ -d /dev/shm && -w /dev/shm ]] && _PC_TMPDIR=/dev/shm
_pc_priv(){ if [[ $(id -u) == 0 ]];then "$@";elif command -v sudo >/dev/null 2>&1;then sudo -n "$@";else return 1;fi; }
# Universal ARM64 clock & 82C thermal guard profile, applied after PortMaster handoff.
# RK3326: GPU 520 MHz / DDR 666 MHz / CPU performance; other SoCs: safe performance governor.
# Set PORTLANDIA_CLOCKS=0 to leave clocks alone.
teslagrad_clock_exec(){
 if [[ $(id -u) == 0 ]];then
  python3 -B "$root/session-profile.py" "$@"
 elif command -v sudo >/dev/null 2>&1;then
  _pc_priv python3 -B "$root/session-profile.py" "$@" 2>/dev/null || python3 -B "$root/session-profile.py" "$@" 2>/dev/null || true
 else
  python3 -B "$root/session-profile.py" "$@" 2>/dev/null || true
 fi
}
teslagrad_frequency_start(){
 TESLAGRAD_SESSION=$(mktemp -d "${_PC_TMPDIR:-/tmp}/teslagrad-session-XXXXXX") || return 1
 teslagrad_clock_exec apply "$TESLAGRAD_SESSION" || true
}
teslagrad_frequency_stop(){
 if [[ -n ${TESLAGRAD_GUARD_PID:-} ]];then
  kill -TERM "$TESLAGRAD_GUARD_PID" 2>/dev/null || true
  wait "$TESLAGRAD_GUARD_PID" 2>/dev/null || true
  TESLAGRAD_GUARD_PID=
 fi
 [[ -n ${TESLAGRAD_SESSION:-} ]] || return 0
 teslagrad_clock_exec restore "$TESLAGRAD_SESSION" || true
 rm -f -- "$TESLAGRAD_SESSION/clock-state.json"
 rmdir -- "$TESLAGRAD_SESSION" 2>/dev/null || true
}
teslagrad_frequency_guard(){
 teslagrad_clock_exec guard "${1:-0}" >/dev/null 2>&1 &
 TESLAGRAD_GUARD_PID=$!
}
