#!/bin/bash
# Run the FMK register-dump comparison test suite.
#
# For each .FMK song we produce two register dumps in the same format
# (frame bank <256 hex bytes>) and compare them:
#   1. fmkplay --regdump  -> the OPL3 register stream our player emits
#   2. dro2regdump.py     -> the OPL3 register stream recovered from a
#                             reference .dro capture (golden output)
#
# Usage:  test/run_tests.sh
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
DRO2REG="$HERE/dro2regdump.py"
FMKPLAY="$ROOT/fmkplay"

if [ ! -x "$FMKPLAY" ]; then
    echo "fmkplay not built; run 'make' in $ROOT first" >&2
    exit 1
fi

echo "=== FMK register-dump test suite ==="
echo "suite root : $HERE"
echo

total=0
fail=0
for fmk in "$HERE"/*.FMK; do
    name="$(basename "$fmk" .FMK)"
    dro="$HERE/$name.dro"
    [ -f "$dro" ] || { echo "SKIP $name (no reference $name.dro)"; continue; }

    fmk_txt="$HERE/${name}_fmk.txt"
    dro_txt="$HERE/${name}_dro.txt"

    # 1) our player's register dump (one line per musical tick, 50 Hz)
    "$FMKPLAY" --regdump -t 170 "$fmk" 1>"$fmk_txt" 2>/dev/null
    # 2) reference dump from the .dro capture
    python3 "$DRO2REG" "$dro" "$dro_txt" 2>/dev/null

    echo "--- $name ---"
    python3 "$HERE/compare_time.py" "$fmk_txt" "$dro_txt" "$dro" --tickrate 50 2>&1 | head -8
    echo
    total=$((total+1))
done

echo "=== done ($total songs checked) ==="
