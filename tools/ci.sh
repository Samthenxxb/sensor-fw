#!/usr/bin/env bash
# The checks GitHub Actions runs (.github/workflows/ci.yml), runnable locally with the same commands.
#
#   tools/ci.sh             everything, in order (~8 minutes, 2 build jobs)
#   tools/ci.sh host        host unit tests (GoogleTest)
#   tools/ci.sh firmware    firmware + all bug variants, warnings as errors
#   tools/ci.sh sim         Robot tests, filter accuracy, 60 s data-link soak   (needs firmware)
#   tools/ci.sh bugs        every planted bug is caught by its safety net       (needs firmware)
#   tools/ci.sh gdb         the FreeRTOS GDB helpers still diagnose the bugs    (needs firmware)
#
# Needs: cmake, ninja, arm-none-eabi-gcc, g++; for sim/bugs/gdb also renode, renode-test,
# gdb-multiarch and the Python packages in tools/requirements.txt.
set -euo pipefail
cd "$(dirname "$0")/.."

JOBS=${JOBS:-2}
RESULTS=${RESULTS:-build/test-results}
BUGS=(stack_overflow leak deadlock priority_inversion priority_inversion_fixed race hardfault)

step() { printf '\n=== %s\n' "$*"; }

host() {
    step "Host unit tests"
    cmake --preset host > /dev/null
    cmake --build --preset host -j "$JOBS"
    mkdir -p "$RESULTS"
    ctest --preset host --output-junit "$PWD/$RESULTS/host-tests.xml"
}

firmware() {
    step "Firmware ($(arm-none-eabi-gcc --version | head -1))"
    cmake --preset target -DFW_WERROR=ON > /dev/null
    cmake --build --preset target -j "$JOBS"
    for bug in "${BUGS[@]}"; do
        step "Firmware with FW_BUG=$bug"
        FW_CMAKE_ARGS="-DFW_WERROR=ON" tools/bug.sh "$bug" --build-only
    done
}

need_firmware() {
    for bug in target "${BUGS[@]/#/bug-}"; do
        elf="build/$bug/firmware.elf"
        [[ -f "$elf" ]] || { echo "missing $elf: run 'tools/ci.sh firmware' first"; exit 1; }
    done
    [[ -f renode/data/signal.resd ]] || python3 tools/gen_signal.py
}

sim() {
    need_firmware
    step "Simulation: Robot tests"
    renode-test -r "$RESULTS/robot-sim" tests/robot/hello.robot
    step "Simulation: filter accuracy against the known input signal"
    python3 tools/check_filter.py --run 10
    step "Simulation: 60 s data-link soak (CRC, sequence numbers, drops)"
    python3 tools/uart_decoder.py --run 60
}

bugs() {
    need_firmware
    step "Bug detection: every planted bug is reported"
    renode-test -r "$RESULTS/robot-bugs" tests/robot/bugs.robot
}

gdb() {
    need_firmware
    step "GDB helpers: rtos-tasks, heap-track, fault-info against the bug builds"
    python3 tests/gdb/test_gdb_helpers.py
}

case "${1:-all}" in
    host|firmware|sim|bugs|gdb) "$1" ;;
    all) host; firmware; sim; bugs; gdb; step "All checks passed" ;;
    *) sed -n '2,12p' "$0"; exit 1 ;;
esac
