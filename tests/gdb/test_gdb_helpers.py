#!/usr/bin/env python3
"""Checks that the FreeRTOS GDB helpers (tools/gdb/freertos.py) still diagnose the planted bugs.

For each case: boot a bug build in Renode with a GDB server, run gdb-multiarch in batch mode with
a short script, and look for the lines docs/debugging_lab.md promises. Needs the bug builds
(tools/bug.sh <name> --build-only), renode and gdb-multiarch on PATH.

    python3 tests/gdb/test_gdb_helpers.py            # all cases
    python3 tests/gdb/test_gdb_helpers.py deadlock   # one case
"""
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# name: (bug build, GDB commands, regexes that must all appear in the output)
# Stack sizes can show one word short (511/511): FreeRTOS aligns the top of each stack down to
# 8 bytes, and where the array lands in RAM depends on the compiler. "used == total" is the check.
CASES = {
    "deadlock": (
        "deadlock",
        ["break bugs::on_stats_second if xTickCount >= 4000", "continue", "rtos-tasks", "rtos-queues"],
        [r'dsp\s+Blocked \(forever\).*mutex "cfg_mutex" \(held by uart\)',
         r'uart\s+Blocked \(forever\).*mutex "cal_mutex" \(held by dsp\)',
         r"raw_samples\s+queue\s+8/8"],
    ),
    "priority_inheritance": (
        "priority_inversion_fixed",
        ["tbreak bugs::on_stats_second if xTickCount >= 2000", "continue",
         "watch -l ((struct QueueDefinition*)bugs::g_log_lock.handle_)->xTasksWaitingToReceive.uxNumberOfItems",
         "continue", "delete", "tbreak xTaskPriorityDisinherit", "continue", "rtos-tasks"],
        [r"flashlog\s+Running\s+4<-1", r'dsp\s+Blocked.*mutex "log_lock" \(held by flashlog\)'],
    ),
    "leak": (
        "leak",
        ["tbreak bugs::on_stats_second if xTickCount >= 2000", "continue", "heap-track on",
         "break bugs::on_stats_second if xTickCount >= 6000", "continue", "heap-report", "heap-blocks"],
        [r"\d+ x\s+64 B\s+from bugs::on_uart_packet", r"vPortFree calls: 0"],
    ),
    "stack_overflow": (
        "stack_overflow",
        ["continue", "rtos-tasks"],
        [r"vApplicationStackOverflowHook .*\"stats\"", r"stats\s+(Running|Ready|Delayed|Blocked).*\s(\d+)/\2 W"],
    ),
    "hardfault": (
        "hardfault",
        ["continue", "fault-info"],
        [r"Breakpoint \d+, hard_fault_report", r"faulting pc .*bugs::on_stats_second.*bugs\.cpp:\d+",
         r"INVSTATE"],
    ),
}

SETUP = [
    "set pagination off", "set confirm off",
    "target remote :{port}", "monitor start",
    f"source {ROOT}/tools/gdb/freertos.py",
    "break vApplicationStackOverflowHook", "break vApplicationMallocFailedHook",
    "break vAssertCalled", "break hard_fault_report",
]


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def run_case(name, bug, commands, expected):
    elf = ROOT / "build" / f"bug-{bug}" / "firmware.elf"
    if not elf.exists():
        return False, f"{elf} not found (build it with: tools/bug.sh {bug} --build-only)"
    port = free_port()
    renode = subprocess.Popen(
        ["renode", "--console", "--disable-gui", "--plain", "-e",
         f"$bin=@{elf}; include @{ROOT}/renode/machine.resc; include @{ROOT}/renode/signal.resc; "
         f"machine StartGdbServer {port}"],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        deadline = time.time() + 60
        for line in renode.stdout:                      # wait until the GDB server listens
            if "GDB server with all CPUs" in line:
                break
            if time.time() > deadline:
                return False, "Renode did not start its GDB server"
        script = [c.format(port=port) for c in SETUP] + commands
        args = ["gdb-multiarch", "-q", "-batch", "-nx", str(elf)]
        for c in script:
            args += ["-ex", c]
        out = subprocess.run(args, capture_output=True, text=True, timeout=240).stdout
    finally:
        renode.kill()
        renode.wait()
    missing = [r for r in expected if not re.search(r, out)]
    if missing:
        return False, "missing: " + " | ".join(missing) + "\n----- gdb output -----\n" + out
    return True, ""


def main():
    names = sys.argv[1:] or list(CASES)
    failed = 0
    for name in names:
        t0 = time.time()
        ok, detail = run_case(name, *CASES[name])
        print(f"{'PASS' if ok else 'FAIL'}  {name}  ({time.time() - t0:.0f} s)", flush=True)
        if not ok:
            failed += 1
            print(detail)
    print(f"{len(names) - failed}/{len(names)} GDB helper checks passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
