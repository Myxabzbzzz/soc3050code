#!/usr/bin/env bash
# ============================================================================
#  macOS simulate launcher - mirrors each edition's simulate.bat
#
#  AVR: builds, copies the shared board next to Main.hex as Board.simu and
#       opens it in SimulIDE.  The vendored SR2 is Windows-only; macOS uses
#       SimulIDE 1.1.0-SR0 (the newest free macOS build), installed by setup.sh.
#       Override with SIMULIDE_APP=/path/to/simulide.app
#  ARM: builds, then opens Wokwi's Nucleo-C031C6 and the lesson's diagram.json.
#
#  Usage:  tools/macos/simulate.sh [lesson-dir]     (default: current directory)
# ============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LESSON_DIR="$(cd "${1:-.}" && pwd)"

"$ROOT/tools/macos/build.sh" "$LESSON_DIR"
cd "$LESSON_DIR"

case "$LESSON_DIR" in
*/projects2026_avr/*)
    APP="${SIMULIDE_APP:-$HOME/opt/SimulIDE/SimulIDE_1.1.0-SR0_MacOs/simulide.app}"
    [[ -d "$APP" ]] || { echo "ERROR: SimulIDE not found at $APP - run tools/macos/setup.sh"; exit 1; }
    cp -f "$ROOT/projects2026_avr/Simulator.simu" Board.simu
    echo "Launching SimulIDE with Board.simu ..."
    echo "  Press Play to start. Serial Monitor: 9600 baud, 8N1."
    open -a "$APP" --args "$LESSON_DIR/Board.simu"
    ;;
*/projects2026_arm/*)
    cat <<EOF

 Simulate in the browser (Wokwi) - free, no account:
   1. In the Wokwi tab open "diagram.json", select all, paste this lesson's
      diagram.json (opened in TextEdit).
   2. Click into the code editor, press F1 ->
      "Upload Firmware and Start Simulation..."
   3. Pick:  $LESSON_DIR/Main.elf

EOF
    [[ -f diagram.json ]] && open -e diagram.json
    open "https://wokwi.com/projects/new/st-nucleo-c031c6"
    ;;
esac
