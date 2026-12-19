#!/bin/bash
# Build, upload to a SummerCart64 and stream its debug output through the
# crash collector. Reconnects after the console is power cycled.
set -e

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$PROJECT_DIR"

ROM="BotBoy64.z64"
COLLECTOR="$PROJECT_DIR/tools/crash_collector.sh"
export CRASH_LOG_FILE="$PROJECT_DIR/crash_logs.txt"
export RDP_LOG_FILE="$PROJECT_DIR/rdp_logs.txt"

make -j"${JOBS:-2}"
sc64deployer upload "$ROM"

: > "$CRASH_LOG_FILE"
: > "$RDP_LOG_FILE"

while true; do
    echo "waiting for SummerCart64..."
    until sc64deployer info >/dev/null 2>&1; do sleep 1; done
    sc64deployer debug 2>&1 | stdbuf -oL "$COLLECTOR" || true
    echo "debug connection lost; power cycle the console or press Ctrl+C"
done
