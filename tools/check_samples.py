#!/usr/bin/env python3
"""Check that the firmware's sensor samples match the signal Renode fed to the sensor.

Thread 3 sends every sample in binary Data packets on the USART3 data link. This script decodes
them (tools/packets.py), lines the raw samples up with renode/data/signal_truth.csv and reports
how far apart they are. It also checks the link itself: no CRC errors, no lost packets.

Firmware tick 0 is not exactly simulation time 0 (Renode starts the first SysTick countdown from its
maximum value, so the first tick arrives ~100 ms late), so the script searches for the constant
time offset that fits best, then checks every sample against the signal at that offset.

The sensor measures 1600 times a second and holds its latest result, so a read returns the signal
as it was at the sensor's last update, up to 0.625 ms earlier. A sample therefore counts as matching
if it equals the signal at any point in that window (after the sensor's 0.244 mg quantisation).

Usage (from the project root):
    python3 tools/check_samples.py --run 5             # runs Renode headless for 5 s, then checks
    python3 tools/check_samples.py --capture link.bin  # checks a data-link capture you saved yourself
    python3 tools/check_samples.py --run 5 --plot samples.png
"""
import argparse
import csv
import pathlib
import statistics
import sys

import packets

ROOT = pathlib.Path(__file__).resolve().parent.parent


SENSOR_STEP_UG = 244          # LIS2DW12 +/-2 g high-performance: 0.244 mg per count
SENSOR_ODR_HZ = 1600          # how often the sensor updates its output registers


def sensor_quantise(g):
    """What the simulated sensor reports for a value: micro-g truncated to whole 0.244 mg counts."""
    import numpy as np
    ug = np.round(np.asarray(g) * 1e6).astype(np.int64)
    return np.trunc(ug / SENSOR_STEP_UG) * SENSOR_STEP_UG / 1e6


def match_to_signal(t_ms, values, truth_csv, max_offset_ms=300.0):
    """Find the time offset that best lines the samples up with the generated signal.
    Returns (offset in signal samples, signal samples per ms, per-sample error in g), where each
    sample's error is its distance to the closest signal value within one sensor update period."""
    import numpy as np
    with open(truth_csv) as f:
        rows = list(csv.DictReader(f))
    t_truth = np.array([float(r["t_s"]) for r in rows[:2]])
    per_ms = round(1.0 / (t_truth[1] - t_truth[0])) / 1000.0
    q = sensor_quantise([float(r["noisy_g"]) for r in rows])
    t = np.asarray(t_ms)
    v = np.asarray(values)
    hold = int(np.ceil(per_ms * 1000.0 / SENSOR_ODR_HZ))   # signal samples per sensor update
    best = None
    for lag in range(hold, int(max_offset_ms * per_ms) + 1):
        idx = (t * per_ms).astype(int) + lag
        if idx[-1] >= len(q):
            break
        err = np.min([np.abs(q[idx - d] - v) for d in range(hold + 1)], axis=0)
        score = float(np.mean(err))
        if best is None or score < best[1]:
            best = (lag, score, err)
    return best[0], per_ms, best[2].tolist()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--run", type=float, metavar="SECONDS", help="run Renode headless and capture the data link")
    src.add_argument("--capture", type=pathlib.Path, help="binary data-link capture to check")
    ap.add_argument("--truth", type=pathlib.Path, default=ROOT / "renode" / "data" / "signal_truth.csv")
    ap.add_argument("--tolerance", type=float, default=0.0003,
                    help="max allowed error in g (default 0.0003: one sensor count plus print rounding)")
    ap.add_argument("--max-offset-ms", type=float, default=300.0, help="largest time offset to search")
    ap.add_argument("--plot", type=pathlib.Path, help="save a plot of samples vs. signal (needs matplotlib)")
    args = ap.parse_args()

    data = packets.capture_with_renode(args.run)[0] if args.run else args.capture.read_bytes()
    link = packets.analyse(data)
    samples = list(zip(link.t_ms, link.raw))
    if len(samples) < 10:
        print(f"FAIL: only {len(samples)} samples decoded from the data link")
        return 1

    t_fw = [t for t, _ in samples]
    v_fw = [v for _, v in samples]
    lag, per_ms, errs = match_to_signal(t_fw, v_fw, args.truth, args.max_offset_ms)
    mean_err = statistics.fmean(errs)
    max_err = max(errs)
    worst = max(range(len(errs)), key=errs.__getitem__)

    steps = {b[0] - a[0] for a, b in zip(samples, samples[1:])}

    print(f"Samples checked : {len(errs)} (t = {samples[0][0]} .. {samples[-1][0]} ms)")
    print(f"Time offset     : {lag / per_ms:.1f} ms (firmware tick 0 vs. simulation time 0)")
    print(f"Error           : mean {mean_err * 1000:.3f} mg, max {max_err * 1000:.3f} mg "
          f"(at t={samples[worst][0]} ms), tolerance {args.tolerance * 1000:.3f} mg")
    print(f"Timestamp steps : {sorted(steps)} ms")
    print(f"Data link       : {link.data_packets} data + {link.stats_packets} stats packets, "
          f"{link.crc_errors} CRC errors, {link.lost_packets} lost packets, {link.sample_gaps} sample gaps")
    st = link.last_stats
    if st:
        print(f"Firmware stats  : {st['samples']} samples, {st['read_errors']} read errors, "
              f"{st['dropped_samples']} dropped, {st['gaps']} gaps")

    ok = max_err <= args.tolerance and len(steps) == 1 and link.healthy()
    if st:
        ok = ok and st["read_errors"] == 0 and st["dropped_samples"] == 0 and st["gaps"] == 0

    if args.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        t0, t1 = samples[0][0], min(samples[-1][0], samples[0][0] + 1000)
        i0, i1 = int(t0 * per_ms) + lag, int(t1 * per_ms) + lag
        fig, ax = plt.subplots(figsize=(11, 4))
        ax.plot([(i - lag) / per_ms for i in range(i0, i1)], noisy[i0:i1], lw=0.8, label="signal fed to sensor")
        pts = [(t, v) for t, v in samples if t0 <= t <= t1]
        ax.plot([p[0] for p in pts], [p[1] for p in pts], "o", ms=3, label="firmware samples")
        ax.set_xlabel("firmware time (ms)")
        ax.set_ylabel("acceleration Z (g)")
        ax.set_title("Phase 5: sampled values vs. generated signal")
        ax.legend()
        fig.tight_layout()
        fig.savefig(args.plot, dpi=120)
        print(f"Plot saved to {args.plot}")

    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
