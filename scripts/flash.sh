#!/usr/bin/env bash
# Build a CMake preset and flash it over ST-LINK with OpenOCD.
# Usage: scripts/flash.sh [Debug|Release]   (default: Debug)
set -euo pipefail
preset="${1:-Debug}"
cd "$(dirname "$0")/.."
cmake --preset "$preset"
cmake --build --preset "$preset"
openocd -f interface/stlink.cfg -f target/stm32l4x.cfg \
  -c "program build/$preset/guitar-looper.elf verify reset exit"
