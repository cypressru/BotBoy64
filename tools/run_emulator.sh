#!/bin/bash
# Build the ROM and launch it in an emulator, capturing crash and RDP
# validation output where the emulator prints it.
#   N64_EMULATOR=cen64 tools/run_emulator.sh
# cen64 with -is-viewer is the only one here that forwards debugf output.
set -e

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$PROJECT_DIR"

ROM="BotBoy64.z64"
EMULATOR="${N64_EMULATOR:-ares}"
COLLECTOR="$PROJECT_DIR/tools/crash_collector.sh"
export CRASH_LOG_FILE="$PROJECT_DIR/crash_logs.txt"
export RDP_LOG_FILE="$PROJECT_DIR/rdp_logs.txt"

make -j"${JOBS:-2}"
[ -f "$ROM" ] || { echo "error: $ROM was not built" >&2; exit 1; }

: > "$CRASH_LOG_FILE"
: > "$RDP_LOG_FILE"

case "$EMULATOR" in
    ares)        ares "$ROM" ;;
    simple64)    simple64-gui "$ROM" ;;
    mupen64plus) mupen64plus "$ROM" 2>&1 | stdbuf -oL "$COLLECTOR" ;;
    cen64)       cen64 -is-viewer -rom "$ROM" 2>&1 | stdbuf -oL "$COLLECTOR" ;;
    *)           "$EMULATOR" "$ROM" 2>&1 | stdbuf -oL "$COLLECTOR" ;;
esac
