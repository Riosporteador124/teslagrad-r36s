#!/usr/bin/env python3
"""Universal Linux ARM64 clock & thermal profile for Teslagrad (all SoCs & CFWs).
- Discovers all CPU cpufreq policies (including big.LITTLE) and GPU/DDR devfreq nodes.
- Never alters voltages or exceeds driver-reported available_frequencies.
- On verified RK3326 boards, pins DDR 666 MHz -> GPU 520 MHz -> CPU performance.
- On all other SoCs, enables safe 'performance' governor where available.
- Thermal guard backs off GPU at 82 C and DDR at 84 C, resuming below 78 C.
- Restores exact pre-launch values on exit."""
import json
import os
import re
import sys
import time
from pathlib import Path

DEVFREQ = Path("/sys/class/devfreq")
CPUFREQ = Path("/sys/devices/system/cpu/cpufreq")
THERMAL = Path("/sys/class/thermal")
COMPAT = Path("/proc/device-tree/compatible")

RK3326_GPU_FULL_HZ = 520000000
RK3326_GPU_SAFE_HZ = 400000000
RK3326_DDR_FULL_HZ = 666000000
RK3326_DDR_SAFE_HZ = 528000000

THERMAL_GPU_BACKOFF_MC = 82000
THERMAL_DDR_BACKOFF_MC = 84000
THERMAL_RESUME_BELOW_MC = 78000
THERMAL_RESUME_DELAY_S = 45.0

GPU_RE = re.compile(r"(gpu|mali|panfrost|lima|adreno|kgsl|pvr|rogue|v3d|g3d)", re.I)
DDR_RE = re.compile(r"(dmc|ddr|memlat)", re.I)


def _read(path):
    try:
        return Path(path).read_text().strip()
    except OSError:
        return None


def _write(path, val):
    Path(path).write_text(str(val) + "\n")


def _is_rk3326():
    raw = _read(COMPAT) or ""
    return "rockchip,rk3326" in raw


def _freqs(device):
    raw = _read(device / "available_frequencies") or ""
    return sorted({int(x) for x in raw.split() if x.isdigit() and int(x) > 0})


def _choose(device, requested):
    vals = _freqs(device)
    if not vals:
        return None
    low = [v for v in vals if v <= requested]
    return max(low) if low else min(vals)


def _set_bounds(device, lo, hi):
    cur_lo = int(_read(device / "min_freq") or 0)
    cur_hi = int(_read(device / "max_freq") or 0)
    order = (("max_freq", hi), ("min_freq", lo)) if (cur_hi and lo > cur_hi) else (("min_freq", lo), ("max_freq", hi))
    for name, val in order:
        if int(_read(device / name) or -1) != val:
            _write(device / name, val)


def _discover_devfreq(pattern):
    found = []
    if DEVFREQ.is_dir():
        for dev in sorted(DEVFREQ.iterdir()):
            if dev.is_dir() and pattern.search(dev.name):
                found.append(dev)
    return found


def _max_temp_mc():
    hi = 0
    if THERMAL.is_dir():
        for z in THERMAL.iterdir():
            raw = _read(z / "temp")
            if raw and raw.lstrip("-").isdigit():
                val = int(raw)
                if 0 < val < 200000:
                    hi = max(hi, val)
    return hi


def _save_node(records, path):
    key = str(path)
    if key not in records:
        val = _read(path)
        if val is not None:
            records[key] = val


def apply_profile(state_file: Path):
    records = {}
    rk3326 = _is_rk3326()

    for ddr in _discover_devfreq(DDR_RE):
        try:
            _save_node(records, ddr / "governor")
            _save_node(records, ddr / "min_freq")
            _save_node(records, ddr / "max_freq")
            if rk3326:
                target = _choose(ddr, RK3326_DDR_FULL_HZ)
                if target:
                    if "performance" in (_read(ddr / "available_governors") or "").split():
                        _write(ddr / "governor", "performance")
                    _set_bounds(ddr, target, target)
                    print(f"[teslagrad/clocks] DDR {ddr.name} pinned {target // 1000000} MHz", flush=True)
            else:
                if "performance" in (_read(ddr / "available_governors") or "").split():
                    _write(ddr / "governor", "performance")
        except OSError as e:
            print(f"[teslagrad/clocks] DDR {ddr.name} skipped: {e}", flush=True)

    for gpu in _discover_devfreq(GPU_RE):
        try:
            _save_node(records, gpu / "governor")
            _save_node(records, gpu / "min_freq")
            _save_node(records, gpu / "max_freq")
            if rk3326:
                target = _choose(gpu, RK3326_GPU_FULL_HZ)
                if target:
                    if "performance" in (_read(gpu / "available_governors") or "").split():
                        _write(gpu / "governor", "performance")
                    _set_bounds(gpu, target, target)
                    print(f"[teslagrad/clocks] GPU {gpu.name} pinned {target // 1000000} MHz", flush=True)
            else:
                if "performance" in (_read(gpu / "available_governors") or "").split():
                    _write(gpu / "governor", "performance")
                    print(f"[teslagrad/clocks] GPU {gpu.name} governor=performance", flush=True)
        except OSError as e:
            print(f"[teslagrad/clocks] GPU {gpu.name} skipped: {e}", flush=True)

    if CPUFREQ.is_dir():
        for pol in sorted(CPUFREQ.glob("policy*")):
            try:
                _save_node(records, pol / "scaling_governor")
                if "performance" in (_read(pol / "scaling_available_governors") or "").split():
                    _write(pol / "scaling_governor", "performance")
                    print(f"[teslagrad/clocks] CPU {pol.name} governor=performance", flush=True)
            except OSError as e:
                print(f"[teslagrad/clocks] CPU {pol.name} skipped: {e}", flush=True)

    state_file.write_text(json.dumps(records, indent=2) + "\n")


def restore_profile(state_file: Path):
    if not state_file.is_file():
        return
    try:
        records = json.loads(state_file.read_text())
    except (OSError, ValueError):
        return
    # Restore max_freq before min_freq and governor last where needed
    for key, val in records.items():
        if key.endswith("max_freq"):
            try:
                _write(key, val)
            except OSError:
                pass
    for key, val in records.items():
        if key.endswith("min_freq"):
            try:
                _write(key, val)
            except OSError:
                pass
    for key, val in records.items():
        if not key.endswith(("min_freq", "max_freq")):
            try:
                _write(key, val)
            except OSError:
                pass
    try:
        state_file.unlink()
    except OSError:
        pass
    print("[teslagrad/clocks] clocks restored", flush=True)


def guard_loop(watch_pid: int):
    rk3326 = _is_rk3326()
    gpus = _discover_devfreq(GPU_RE)
    ddrs = _discover_devfreq(DDR_RE)
    backed_gpu = False
    backed_ddr = False
    cool_since = None
    while True:
        if watch_pid > 0:
            try:
                os.kill(watch_pid, 0)
            except OSError:
                break
        temp = _max_temp_mc()
        now = time.monotonic()
        if rk3326 and temp >= THERMAL_GPU_BACKOFF_MC and not backed_gpu:
            for g in gpus:
                safe = _choose(g, RK3326_GPU_SAFE_HZ)
                if safe:
                    try:
                        _set_bounds(g, safe, safe)
                    except OSError:
                        pass
            backed_gpu = True
            cool_since = None
            print(f"[teslagrad/clocks] thermal backoff GPU {temp/1000:.1f}C", flush=True)
        if rk3326 and temp >= THERMAL_DDR_BACKOFF_MC and not backed_ddr:
            for d in ddrs:
                safe = _choose(d, RK3326_DDR_SAFE_HZ)
                if safe:
                    try:
                        _set_bounds(d, safe, safe)
                    except OSError:
                        pass
            backed_ddr = True
            cool_since = None
            print(f"[teslagrad/clocks] thermal backoff DDR {temp/1000:.1f}C", flush=True)
        if (backed_gpu or backed_ddr) and temp <= THERMAL_RESUME_BELOW_MC:
            if cool_since is None:
                cool_since = now
            elif now - cool_since >= THERMAL_RESUME_DELAY_S:
                if backed_ddr:
                    for d in ddrs:
                        full = _choose(d, RK3326_DDR_FULL_HZ)
                        if full:
                            try:
                                _set_bounds(d, full, full)
                            except OSError:
                                pass
                    backed_ddr = False
                if backed_gpu:
                    for g in gpus:
                        full = _choose(g, RK3326_GPU_FULL_HZ)
                        if full:
                            try:
                                _set_bounds(g, full, full)
                            except OSError:
                                pass
                    backed_gpu = False
                cool_since = None
                print(f"[teslagrad/clocks] thermal resume {temp/1000:.1f}C", flush=True)
        elif temp > THERMAL_RESUME_BELOW_MC:
            cool_since = None
        time.sleep(3.0)


def main():
    if len(sys.argv) < 3:
        return 0
    action = sys.argv[1]
    arg = sys.argv[2]
    if action == "guard":
        guard_loop(int(arg) if arg.isdigit() else 0)
        return 0
    directory = Path(arg)
    assert directory.parent == Path("/dev/shm") and directory.name.startswith("teslagrad-session-")
    state_file = directory / "clock-state.json"
    if action == "apply":
        apply_profile(state_file)
    elif action == "restore":
        restore_profile(state_file)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError) as e:
        print("Optional profile unavailable: " + str(e), flush=True)
