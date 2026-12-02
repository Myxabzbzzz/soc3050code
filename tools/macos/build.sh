#!/usr/bin/env bash
# ============================================================================
#  macOS build engine for projects2026_avr/ and projects2026_arm/
#
#  The vendored toolchains under tools/ are Windows .exe files, so on macOS
#  this uses Homebrew's avr-gcc and Arm GNU Toolchain instead (see
#  tools/macos/setup.sh).  It mirrors _build/build-lesson.bat of each edition:
#  TARGET and LIBS are read from the lesson's own build.bat, so nothing in the
#  lesson folders needs a macOS twin.
#
#  Usage:  tools/macos/build.sh [lesson-dir]     (default: current directory)
# ============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LESSON_DIR="$(cd "${1:-.}" && pwd)"
cd "$LESSON_DIR"
LESSON="$(basename "$LESSON_DIR")"

[[ -f Main.c ]] || { echo "ERROR: Main.c not found in $LESSON_DIR"; exit 1; }

# Pull `set NAME=value` out of a .bat file (quoted or not).
bat_var() {
    local name="$1" file="$2"
    [[ -f "$file" ]] || return 0
    sed -nE "s/^[[:space:]]*[sS][eE][tT][[:space:]]+\"?${name}=([^\"]*)\"?[[:space:]]*\r?$/\1/p" "$file" | tail -1 | tr -d '\r'
}

LIBS="$(bat_var LIBS build.bat)"

case "$LESSON_DIR" in
*/projects2026_avr/*)
    command -v avr-gcc >/dev/null || { echo "ERROR: avr-gcc not found - run tools/macos/setup.sh"; exit 1; }
    echo "Building $LESSON ..."
    SOURCES=(Main.c)
    for L in $LIBS; do
        [[ -f "$ROOT/shared_libs/$L.c" ]] || { echo "ERROR: shared library \"$L.c\" does not exist."; exit 1; }
        SOURCES+=("$ROOT/shared_libs/$L.c")
    done
    avr-gcc -mmcu=atmega128 -DF_CPU=16000000UL -DBAUD=9600 -Os -Wall -Wextra \
        -ffunction-sections -fdata-sections -I. -I"$ROOT/shared_libs" \
        "${SOURCES[@]}" -Wl,--gc-sections -o Main.elf
    avr-objcopy -O ihex -R .eeprom Main.elf Main.hex
    echo; avr-size Main.elf; echo
    echo "Build OK: Main.hex created"
    ;;
*/projects2026_arm/*)
    command -v arm-none-eabi-gcc >/dev/null || { echo "ERROR: arm-none-eabi-gcc not found - run tools/macos/setup.sh"; exit 1; }
    TARGET="$(bat_var TARGET build.bat)"; TARGET="${TARGET:-c031c6}"
    TCFG="$ROOT/projects2026_arm/_targets/$TARGET.bat"
    [[ -f "$TCFG" ]] || { echo "ERROR: unknown target \"$TARGET\""; exit 1; }
    MCUFLAGS="$(bat_var MCUFLAGS "$TCFG")"
    DEVDEF="$(bat_var DEVDEF "$TCFG")"
    DEVINC="$(bat_var DEVINC "$TCFG" | tr '\\' '/')"
    WOKWIBOARD="$(bat_var WOKWIBOARD "$TCFG")"
    [[ -n "$MCUFLAGS" && -n "$DEVINC" ]] || { echo "ERROR: target \"$TARGET\" did not set MCUFLAGS/DEVINC"; exit 1; }

    STARTUP_DIR="$ROOT/projects2026_arm/_startup/$TARGET"
    LDSCRIPT="link.ld"; [[ -f link.ld ]] || LDSCRIPT="$STARTUP_DIR/link.ld"

    echo "Building $LESSON  [target $TARGET] ..."
    SOURCES=(*.c)
    [[ -f startup.c ]] || SOURCES+=("$STARTUP_DIR/startup.c")
    for L in $LIBS; do
        [[ -f "$ROOT/projects2026_arm/_lib/$L.c" ]] || { echo "ERROR: shared library \"$L.c\" does not exist in _lib/."; exit 1; }
        SOURCES+=("$ROOT/projects2026_arm/_lib/$L.c")
    done
    # shellcheck disable=SC2086  # MCUFLAGS/DEVDEF are intentionally word-split
    arm-none-eabi-gcc $MCUFLAGS $DEVDEF -Os -g3 -std=c11 -Wall -Wextra \
        -ffunction-sections -fdata-sections -I. \
        -I"$ROOT/tools/cmsis/Core/Include" -I"$ROOT/tools/cmsis/$DEVINC" \
        -I"$ROOT/projects2026_arm/_lib" \
        "${SOURCES[@]}" --specs=nano.specs -T"$LDSCRIPT" \
        -Wl,--gc-sections -Wl,-Map=Main.map -Wl,--print-memory-usage -o Main.elf
    arm-none-eabi-objcopy -O ihex Main.elf Main.hex
    arm-none-eabi-objcopy -O binary Main.elf Main.bin
    echo; arm-none-eabi-size -A Main.elf; echo
    echo "Build OK: Main.elf, Main.hex and Main.bin created"
    echo "Simulate: tools/macos/simulate.sh, or upload Main.elf at"
    echo "          https://wokwi.com/projects/new/$WOKWIBOARD"
    ;;
*)
    echo "ERROR: $LESSON_DIR is not inside projects2026_avr/ or projects2026_arm/"
    echo "       (the archived projects/ tree is Windows-only)"
    exit 1
    ;;
esac
