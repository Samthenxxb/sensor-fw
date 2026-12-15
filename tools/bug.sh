#!/usr/bin/env bash
# Build a firmware with one deliberate bug and open it in Renode, ready for GDB.
#
#   tools/bug.sh leak                 build build/bug-leak and start Renode (GDB server on :3333)
#   tools/bug.sh leak --build-only    just build
#   FW_CMAKE_ARGS="-DFW_WERROR=ON" tools/bug.sh leak --build-only    extra CMake options (CI)
#
# Then, in a second terminal:
#   gdb-multiarch build/bug-leak/firmware.elf -x tools/gdb/renode.gdb
#
# Bugs: stack_overflow leak deadlock priority_inversion priority_inversion_fixed race hardfault
# See docs/debugging_lab.md for what to look for in each one.
set -euo pipefail
cd "$(dirname "$0")/.."

bug="${1:-}"
choices="stack_overflow leak deadlock priority_inversion priority_inversion_fixed race hardfault"
if [[ -z "$bug" || " $choices " != *" $bug "* ]]; then
    echo "usage: tools/bug.sh <bug> [--build-only]"
    echo "bugs: $choices"
    exit 1
fi

dir="build/bug-$bug"
# Reuse the FreeRTOS/CMSIS sources the normal build already downloaded (no extra git clones)
reuse=()
for dep in freertos_kernel cmsis_core cmsis_device_f4; do
    src="$PWD/build/target/_deps/$dep-src"
    [[ -d "$src" ]] && reuse+=("-DFETCHCONTENT_SOURCE_DIR_${dep^^}=$src")
done
# shellcheck disable=SC2086
cmake -S . -B "$dir" -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake \
      -DCMAKE_BUILD_TYPE=Debug -DFW_BUG="$bug" "${reuse[@]}" ${FW_CMAKE_ARGS:-} > /dev/null
cmake --build "$dir" -j 2

[[ "${2:-}" == "--build-only" ]] && exit 0

[[ -f renode/data/signal.resd ]] || python3 tools/gen_signal.py
echo
echo "Starting Renode. In another terminal run:"
echo "    gdb-multiarch $dir/firmware.elf -x tools/gdb/renode.gdb"
echo
exec renode -e "\$bin=@$PWD/$dir/firmware.elf; include @$PWD/renode/run.resc"
