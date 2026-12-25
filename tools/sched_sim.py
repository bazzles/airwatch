#!/usr/bin/env python3
"""Detection odds of the channel plans, for catching regressions in CI.

Reads the plans straight from the firmware - the main board's SCAN_CHANNELS,
dwell (channelHopMs, and DWELL_BT_BOARD_MS while the Bluetooth board covers
Bluetooth: the "2.4GHz BT board" cases) and Bluetooth scan window / interval, and the 5 GHz
board's BASE_CH / DFS_CH / DWELL_MS / DFS_EVERY (DFS_EVERY_FAST while driving
fast: the "5GHz fast" cases) - and simulates a device in
range for 2, 5 or 10 seconds: an access point beaconing every 102.4 ms on
each channel, and Bluetooth advertisers every 100 / 250 / 1000 ms. It prints
the chance of hearing it at least once, and compares with
tools/sched_baseline.json: a drop of more than TOLERANCE in any case fails,
so a plan change that makes some case worse has to be a decision (rerun with
--update and commit the new baseline), not an accident.

A model, not a measurement. Its assumptions:
  - a beacon on the channel the radio is on is decoded with Q_ON, one channel
    away Q_ADJ1, two away Q_ADJ2 (2.4 GHz channels overlap); 5 GHz: only on
    its own channel;
  - the first SWITCH_MS of each stop hears nothing (the channel change);
  - on the main board, Bluetooth scanning takes the radio for its window in
    every interval (shared radio: Wi-Fi hears nothing then);
  - a Bluetooth advert is heard when it falls in the scan window (Q_BLE);
  - the start of the encounter, the beacon phase and the scan phase are random.
The plain sweep, and the sweep while a lead is tracked: then every other stop
is a visit to the lead's channel (TRACK_DWELL_MS on the main board, the focus
channel on the 5 GHz board), unless the sweep is on that channel or goes there
next. That takes about three eighths of the time away from every other
channel, for at most TRACK_MAX_MS per device: the "tracking ch1" and "focus
ch149" cases are a second device on another channel during it. (This used to
say tracking only adds visits and the numbers are a floor: true for the lead,
not for anything else in range.)
Left out: the dwell extension (DWELL_EXTEND_MS, once per stop for a new
target's name: 150 ms more on one channel, so a later stop comes that much
later), a tracking or focus channel the radio refuses, the end of tracking
inside the window, and a manual dwell or channel lock.

    python3 tools/sched_sim.py            # compare with the baseline
    python3 tools/sched_sim.py --update   # write the baseline
"""
import json
import os
import random
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
BASELINE = os.path.join(ROOT, "tools", "sched_baseline.json")
TRIALS = 4000
TOLERANCE = 0.03            # 3 points: well above the sampling noise (~1 point) at TRIALS
WINDOWS_S = (2, 5, 10)
Q_ON, Q_ADJ1, Q_ADJ2, Q_BLE = 0.7, 0.35, 0.1, 0.9
SWITCH_MS = 3
BEACON_MS = 102.4


def _src(path):
    """The source without comments (a number in a comment is not part of a plan)."""
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        src = f.read()
    src = re.sub(r"/\*.*?\*/", " ", src, flags=re.S)
    return re.sub(r"//[^\n]*", " ", src)


def _const(src, name, default=None):
    m = re.search(rf"\b{name}\s*=\s*(\d+)\b", src) or re.search(rf"#define\s+{name}\s+(\d+)\b", src)
    if m:
        return int(m.group(1))
    if default is None or re.search(rf"\b{name}\b", src):    # there, but not in a form read here
        raise SystemExit(f"sched_sim: {name} not found (or not a plain number) in the firmware")
    return default


def _list(src, name):
    m = re.search(rf"\b{name}\[\]\s*=\s*\{{([^}}]*)\}}", src)
    if not m:
        raise SystemExit(f"sched_sim: {name}[] not found in the firmware")
    return [int(x) for x in re.findall(r"\d+", m.group(1))]


def plans():
    main = _src("airwatch_v2/airwatch_v2.ino")
    c5 = _src("airwatch_c5/airwatch_c5.ino")
    m = re.search(r"uint32_t\s+channelHopMs\s*=\s*(\d+)", main)
    if not m:
        raise SystemExit("sched_sim: channelHopMs not found in the firmware")
    p24 = {"stops": [(ch, int(m.group(1))) for ch in _list(main, "SCAN_CHANNELS")],
           "ble_window": _const(main, "BLE_SCAN_WINDOW_MS"), "ble_interval": _const(main, "BLE_SCAN_INTERVAL_MS"),
           "track_dwell": _const(main, "TRACK_DWELL_MS")}
    # three-board build: the Bluetooth board covers Bluetooth, this board's own
    # scan is off (the radio is Wi-Fi's all the time) and the dwell is shorter
    bt = _const(main, "DWELL_BT_BOARD_MS")
    if bt:
        p24["bt_board"] = {"stops": [(ch, bt) for ch in _list(main, "SCAN_CHANNELS")]}
    base, dfs = _list(c5, "BASE_CH"), _list(c5, "DFS_CH")
    dwell, every = _const(c5, "DWELL_MS"), _const(c5, "DFS_EVERY", 1)

    def cycle(every):
        # one full cycle: every DFS channel once, one after each `every` rounds of the base channels
        stops = []
        for i in range(len(dfs) * every):
            stops += [(ch, dwell) for ch in base]
            if (i + 1) % every == 0:
                stops.append((dfs[(i + 1) // every - 1], dwell))
        return stops
    p5 = {"stops": cycle(every), "dwell": dwell}
    fast = _const(c5, "DFS_EVERY_FAST", 0)
    if fast:
        p5["fast"] = {"stops": cycle(fast)}
    return p24, p5


def tracked(stops, ch, dwell):
    """The cycle while ch is tracked: after each stop a visit to ch, unless the
    radio is on it already or the cycle goes there next (the hop code of both boards)."""
    out = []
    for i, (c, d) in enumerate(stops):
        out.append((c, d))
        if ch != c and ch != stops[(i + 1) % len(stops)][0]:
            out.append((ch, dwell))
    return out


def _timeline(stops):
    t, out = 0, []
    for ch, d in stops:
        out.append((t, t + d, ch))
        t += d
    return out, t


def _on(timeline, period, t):
    """The stop (start, end, channel) the radio is on at time t."""
    t %= period
    lo, hi = 0, len(timeline) - 1
    while lo < hi:
        mid = (lo + hi) // 2
        if timeline[mid][1] <= t:
            lo = mid + 1
        else:
            hi = mid
    return timeline[lo], t


def _q(radio_ch, ap_ch, band5):
    d = abs(radio_ch - ap_ch)
    if band5:
        return Q_ON if d == 0 else 0.0
    return Q_ON if d == 0 else Q_ADJ1 if d == 1 else Q_ADJ2 if d == 2 else 0.0


def wifi_odds(plan, ap_ch, window_s, rng, band5=False, ble=None):
    timeline, period = _timeline(plan["stops"])
    heard = 0
    for _ in range(TRIALS):
        start = rng.uniform(0, period)
        phase = rng.uniform(0, BEACON_MS)
        ble_phase = rng.uniform(0, ble["ble_interval"]) if ble else 0
        t = start + phase
        while t < start + window_s * 1000:
            (s0, _s1, ch), tm = _on(timeline, period, t)
            if tm - s0 >= SWITCH_MS and not (ble and (t - ble_phase) % ble["ble_interval"] < ble["ble_window"]):
                if rng.random() < _q(ch, ap_ch, band5):
                    heard += 1
                    break
            t += BEACON_MS
    return heard / TRIALS


def ble_odds(plan, adv_ms, window_s, rng):
    heard = 0
    for _ in range(TRIALS):
        phase = rng.uniform(0, plan["ble_interval"])
        t = rng.uniform(0, adv_ms)
        while t < window_s * 1000:
            if (t - phase) % plan["ble_interval"] < plan["ble_window"] and rng.random() < Q_BLE:
                heard += 1
                break
            t += adv_ms + rng.uniform(0, 10)          # advertising delay: 0-10 ms each event
    return heard / TRIALS


def run():
    p24, p5 = plans()
    rng = random.Random(20261221)
    out = {}
    for ch in range(1, 12):
        for w in WINDOWS_S:
            out[f"2.4GHz ch{ch} {w}s"] = wifi_odds(p24, ch, w, rng, ble=p24)
    for adv in (100, 250, 1000):
        for w in WINDOWS_S:
            out[f"BLE every {adv}ms {w}s"] = ble_odds(p24, adv, w, rng)
    for ch in (36, 149, 165, 100):
        for w in WINDOWS_S:
            out[f"5GHz ch{ch} {w}s"] = wifi_odds(p5, ch, w, rng, band5=True)
    if "bt_board" in p24:                        # last: the cases above keep their random draws
        for ch in range(1, 12):
            for w in WINDOWS_S:
                out[f"2.4GHz BT board ch{ch} {w}s"] = wifi_odds(p24["bt_board"], ch, w, rng)
    if "fast" in p5:                             # driving fast: short passes, so 1 s too
        for ch in (36, 149, 165, 100):
            for w in (1,) + WINDOWS_S:
                out[f"5GHz fast ch{ch} {w}s"] = wifi_odds(p5["fast"], ch, w, rng, band5=True)
    # a lead is being tracked on channel 1 (149): a second device on another channel
    t24 = dict(p24, stops=tracked(p24["stops"], 1, p24["track_dwell"]))
    for ch in (6, 11, 3, 9, 4):
        for w in WINDOWS_S:
            out[f"2.4GHz tracking ch1, ch{ch} {w}s"] = wifi_odds(t24, ch, w, rng, ble=p24)
    if "bt_board" in p24:
        tbt = {"stops": tracked(p24["bt_board"]["stops"], 1, p24["track_dwell"])}
        for ch in (6, 11, 3, 9, 4):
            for w in WINDOWS_S:
                out[f"2.4GHz BT board tracking ch1, ch{ch} {w}s"] = wifi_odds(tbt, ch, w, rng)
    t5 = {"stops": tracked(p5["stops"], 149, p5["dwell"])}
    for ch in (36, 165, 100):
        for w in WINDOWS_S:
            out[f"5GHz focus ch149, ch{ch} {w}s"] = wifi_odds(t5, ch, w, rng, band5=True)
    return {k: round(v, 3) for k, v in out.items()}


def main():
    now = run()
    if "--update" in sys.argv:
        with open(BASELINE, "w", encoding="utf-8") as f:
            json.dump(now, f, indent=1, sort_keys=True)
            f.write("\n")
        print(f"baseline written: {len(now)} cases")
        return 0
    try:
        with open(BASELINE, encoding="utf-8") as f:
            base = json.load(f)
    except OSError:
        raise SystemExit("sched_sim: no baseline (run with --update)")
    worse = []
    for k, v in now.items():
        b = base.get(k)
        flag = ""
        if b is None:
            flag = "  (new)"
        elif v < b - TOLERANCE:
            flag = f"  WORSE than {b:.2f}"
            worse.append(k)
        elif v > b + TOLERANCE:
            flag = f"  better than {b:.2f}"
        print(f"{k:40s} {v:5.2f}{flag}")
    gone = sorted(set(base) - set(now))
    if gone:
        print("cases no longer computed:", ", ".join(gone))
    if worse or gone:
        print(f"\n{len(worse)} case(s) worse by more than {TOLERANCE:.2f}. If that is the intended trade-off, "
              "rerun with --update and commit tools/sched_baseline.json with the change.")
        return 1
    print(f"\n{len(now)} cases: none worse than the baseline")
    return 0


if __name__ == "__main__":
    sys.exit(main())
