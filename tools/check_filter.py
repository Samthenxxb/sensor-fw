#!/usr/bin/env python3
"""Check Thread 2's bandpass filter running on the (simulated) target.

Thread 3 sends every raw and filtered sample in binary Data packets on the USART3 data link.
This script decodes them (tools/packets.py), feeds the firmware's own raw samples through scipy's
float64 version of the same filter (tools/design_filter.py) and compares the outputs one by one.

It also lines the samples up with the generated signal (renode/data/signal_truth.csv) to report
how much of the unwanted baseline and noise the filter removed.

Usage (from the project root):
    python3 tools/check_filter.py --run 6
    python3 tools/check_filter.py --run 6 --plot filter.png
    python3 tools/check_filter.py --capture link.bin
"""
import argparse
import csv
import pathlib
import sys

import numpy as np
import scipy.signal as sg

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import design_filter                     # noqa: E402  (same filter as the firmware)
import packets                           # noqa: E402
from check_samples import match_to_signal  # noqa: E402

PERIOD_MS = 2


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--run", type=float, metavar="SECONDS", help="run Renode headless and capture the data link")
    src.add_argument("--capture", type=pathlib.Path, help="binary data-link capture to check")
    ap.add_argument("--truth", type=pathlib.Path, default=ROOT / "renode" / "data" / "signal_truth.csv")
    ap.add_argument("--tolerance", type=float, default=0.0005, help="max filter error in g (default 0.5 mg)")
    ap.add_argument("--plot", type=pathlib.Path, help="save a plot (needs matplotlib)")
    args = ap.parse_args()

    data = packets.capture_with_renode(args.run)[0] if args.run else args.capture.read_bytes()
    link = packets.analyse(data)
    if len(link.t_ms) < 20:
        print(f"FAIL: only {len(link.t_ms)} samples decoded from the data link")
        return 1
    t_fw = np.array(link.t_ms)
    raw_fw = np.array(link.raw)
    filt_fw = np.array(link.filtered)
    pts = link.t_ms

    with args.truth.open() as f:
        rows = list(csv.DictReader(f))
    clean = np.array([float(r["clean_g"]) for r in rows])

    steps = set(np.diff(t_fw).tolist())
    if steps != {PERIOD_MS}:
        print(f"FAIL: samples are not continuous every {PERIOD_MS} ms (steps seen: {sorted(steps)[:5]})")
        return 1

    # 1. The firmware's raw samples through scipy's float64 filter, from the very first sample
    sos = design_filter.design()
    y_ref = sg.sosfilt(sos, raw_fw)
    filt_err = np.abs(y_ref - filt_fw)

    # 2. Line up with the generated signal (Renode's first tick comes ~100 ms late) and check the
    #    raw samples are what the simulated sensor should report
    lag, per_ms, raw_errs = match_to_signal(t_fw, raw_fw, args.truth)
    raw_err = max(raw_errs)
    idx = (t_fw * per_ms).astype(int) + lag
    y_clean = sg.sosfilt(sos, clean[idx])   # what a perfect, noise-free input would give

    # 3. How much unwanted signal is left (after the 2 s start-up transient)
    t0 = t_fw[0]
    t_all = t_fw
    x = raw_fw
    settled = t_fw - t0 >= 2000
    before = (raw_fw - clean[idx])[settled]
    after = (filt_fw - y_clean)[settled]
    rms = lambda v: float(np.sqrt(np.mean((v - v.mean()) ** 2)))   # noqa: E731

    print(f"Filtered samples checked : {len(pts)} (t = {t_fw[0]} .. {t_fw[-1]} ms, every {PERIOD_MS} ms)")
    print(f"Filter vs scipy (float64): mean {filt_err.mean() * 1000:.4f} mg, max {filt_err.max() * 1000:.4f} mg "
          f"(tolerance {args.tolerance * 1000:.2f} mg; packets carry 0.1 mg steps)")
    print(f"Raw vs generated signal  : max {raw_err * 1000:.3f} mg, time offset {lag / per_ms:.1f} ms")
    if settled.any():
        print(f"Unwanted signal (RMS)    : {rms(before) * 1000:.1f} mg before filter -> {rms(after) * 1000:.1f} mg after "
              f"({20 * np.log10(rms(before) / rms(after)):.1f} dB less)")
        print("  (what's left is white noise inside the 1-30 Hz band, which no filter can separate from the signal)")

    print(f"Data link                : {link.data_packets} data packets, {link.crc_errors} CRC errors, "
          f"{link.lost_packets} lost packets, {link.sample_gaps} sample gaps")
    ok = filt_err.max() <= args.tolerance and raw_err <= 0.0003 and link.healthy()

    if args.plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        win = (t_all >= t0 + 2000) & (t_all < t0 + 3000)
        wfw = (t_fw >= t0 + 2000) & (t_fw < t0 + 3000)
        fig, (a1, a2) = plt.subplots(2, 1, figsize=(11, 6.5), sharex=True)
        a1.plot(t_fw[wfw], raw_fw[wfw], lw=0.9, color="0.45", label="firmware raw samples (500 Hz)")
        a1.set_ylabel("acceleration Z (g)")
        a1.set_title("Input: 1 g baseline + 5/12 Hz vibration + 120/180 Hz hum + noise")
        a1.legend(loc="upper right")
        a2.plot(t_all[win], y_clean[win], lw=1.4, color="tab:green", label="ideal: clean vibration through the same filter")
        a2.plot(t_fw[wfw], filt_fw[wfw], "o", ms=2.2, color="tab:red", label="firmware filtered output")
        a2.set_ylabel("acceleration Z (g)")
        a2.set_xlabel("firmware time (ms)")
        a2.set_title("Output of Thread 2's 1-30 Hz IIR bandpass")
        a2.legend(loc="upper right")
        fig.tight_layout()
        fig.savefig(args.plot, dpi=110)
        print(f"Plot saved to {args.plot}")

    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
