#!/usr/bin/env python3
"""Generate the virtual sensor's input signal and convert it to Renode's RESD format.

The signal imitates a vibration sensor (LIS2DW12 accelerometer) on a machine, Z axis, in g:

    noisy = baseline                (1 g gravity + slow 0.05 Hz tilt wander)  <- below the passband
          + wanted vibration        (5 Hz and 12 Hz components)                <- what the filter must keep
          + high-frequency noise    (120 Hz and 180 Hz motor hum + white noise) <- what the filter must remove
X and Y stay at 0 g.

Outputs (in renode/data/ by default):
    signal_truth.csv   t_s, noisy_g, clean_g, drift_g   -> ground truth for checking (Phase 5) and the filter (Phase 6)
    signal_resd.csv    x, y, z columns in micro-g       -> input for Renode's csv2resd tool
    signal.resd        what Renode feeds to the sensor

Usage:
    python3 tools/gen_signal.py                 # defaults: 2 kHz, 60 s, seed 42
    python3 tools/gen_signal.py --duration 120  # longer signal
"""
import argparse
import csv
import pathlib
import shutil
import subprocess
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent


def find_csv2resd(renode_dir: str | None) -> pathlib.Path:
    """Locate Renode's csv2resd.py: --renode-dir, else next to the 'renode' command on PATH."""
    candidates = []
    if renode_dir:
        candidates.append(pathlib.Path(renode_dir))
    exe = shutil.which("renode")
    if exe:
        candidates.append(pathlib.Path(exe).resolve().parent)
    for base in candidates:
        tool = base / "tools" / "csv2resd" / "csv2resd.py"
        if tool.exists():
            return tool
    sys.exit("Could not find Renode's tools/csv2resd/csv2resd.py. "
             "Make sure 'renode' is on your PATH or pass --renode-dir ~/tools/renode")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rate", type=float, default=2000.0, help="signal sample rate in Hz (default 2000)")
    ap.add_argument("--duration", type=float, default=60.0, help="length in seconds (default 60)")
    ap.add_argument("--seed", type=int, default=42, help="random seed for the white noise (default 42)")
    ap.add_argument("--out-dir", default=str(ROOT / "renode" / "data"))
    ap.add_argument("--renode-dir", default=None, help="Renode install folder, if 'renode' isn't on PATH")
    args = ap.parse_args()

    out = pathlib.Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    n = int(round(args.rate * args.duration))
    t = np.arange(n) / args.rate
    rng = np.random.default_rng(args.seed)

    drift = 1.0 + 0.1 * np.sin(2 * np.pi * 0.05 * t)
    clean = 0.20 * np.sin(2 * np.pi * 5.0 * t) + 0.10 * np.sin(2 * np.pi * 12.0 * t + 0.7)
    noise = (0.10 * np.sin(2 * np.pi * 120.0 * t)
             + 0.05 * np.sin(2 * np.pi * 180.0 * t + 1.3)
             + rng.normal(0.0, 0.03, n))
    noisy = drift + clean + noise

    truth_path = out / "signal_truth.csv"
    with truth_path.open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["t_s", "noisy_g", "clean_g", "drift_g"])
        for row in zip(t, noisy, clean, drift):
            w.writerow([f"{row[0]:.6f}", f"{row[1]:.6f}", f"{row[2]:.6f}", f"{row[3]:.6f}"])

    resd_csv = out / "signal_resd.csv"
    with resd_csv.open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["x", "y", "z"])
        for v in noisy:
            w.writerow([0, 0, int(round(v * 1e6))])   # RESD acceleration unit: micro-g

    resd = out / "signal.resd"
    tool = find_csv2resd(args.renode_dir)
    subprocess.run([sys.executable, str(tool),
                    "--input", str(resd_csv),
                    "--map", "acceleration:x,y,z:x,y,z:0",
                    "--start-time", "0",
                    "--frequency", str(int(args.rate)),
                    str(resd)], check=True)

    print(f"{n} samples at {args.rate:g} Hz ({args.duration:g} s)")
    print(f"  range {noisy.min():.3f} .. {noisy.max():.3f} g")
    print(f"  wrote {truth_path.relative_to(ROOT)}, {resd_csv.relative_to(ROOT)}, {resd.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
