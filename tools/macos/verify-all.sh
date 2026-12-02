#!/usr/bin/env bash
# ============================================================================
#  macOS counterpart of projects2026_avr/_build/verify-all.ps1, covering both
#  editions: builds every NN_* lesson and checks Main.hex is real Intel HEX
#  (every line a ':' record, ending in the EOF record), not just that it exists.
#
#  Usage:  tools/macos/verify-all.sh [avr|arm]     (default: both)
# ============================================================================
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TREES=()
case "${1:-all}" in
    avr) TREES=(projects2026_avr) ;;
    arm) TREES=(projects2026_arm) ;;
    *)   TREES=(projects2026_avr projects2026_arm) ;;
esac

pass=0; fail=0; failed=()
for tree in "${TREES[@]}"; do
    for dir in "$ROOT/$tree"/[0-9][0-9]_*/; do
        dir="${dir%/}"; name="$tree/$(basename "$dir")"
        [[ -f "$dir/Main.c" ]] || continue   # theory-only lessons have no code
        log="$("$ROOT/tools/macos/build.sh" "$dir" 2>&1)"; rc=$?
        hex="$dir/Main.hex"
        if [[ $rc -eq 0 && -s "$hex" ]] \
           && ! grep -qv '^:[0-9A-Fa-f]*'$'\r''\{0,1\}$' "$hex" \
           && tail -1 "$hex" | grep -q '^:00000001FF'; then
            printf '  OK    %-45s %6d bytes hex, %d warnings\n' "$name" "$(wc -c <"$hex")" "$(grep -c 'warning:' <<<"$log")"
            pass=$((pass+1))
        else
            printf '  FAIL  %s\n' "$name"; echo "$log" | grep -E 'error|ERROR' | head -5 | sed 's/^/        /'
            fail=$((fail+1)); failed+=("$name")
        fi
    done
done
echo; echo "$pass passed, $fail failed"
[[ $fail -eq 0 ]]
