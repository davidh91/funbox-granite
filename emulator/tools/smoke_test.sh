#!/usr/bin/env bash
# FunBox emulator smoke test: run every built effect with fbrender and check that
# it boots, stops cleanly, and gives finite, non-silent output.
#   tools/smoke_test.sh <build dir>
set -u
BUILD=${1:-build}
OUT=$(mktemp -d)
FBRENDER="$BUILD/fbrender"
[ -x "$FBRENDER" ] || FBRENDER="$BUILD/fbrender.exe"

fail=0
count=0
for fx in "$BUILD"/effects/*.fbfx; do
    name=$(basename "$fx" .fbfx)
    count=$((count + 1))
    # Knobs at noon, effect on (tap FS 1), two notes for the synths
    log=$("$FBRENDER" "$fx" --out "$OUT/$name.wav" --seconds 3 \
        --knob 1=0.5 --knob 2=0.5 --knob 3=0.5 --knob 4=0.5 --knob 5=0.5 --knob 6=0.5 \
        --tap fs1@0.1 --note 45@0.2:1 --note 57@1.5:1 --check 2>&1)
    code=$?
    summary=$(echo "$log" | grep -o 'peak.*' | tail -1)
    if [ $code -ne 0 ] || ! echo "$summary" | grep -q 'stopped 1'; then
        echo "FAIL $name (exit $code)"
        echo "$log" | sed 's/^/    /'
        fail=$((fail + 1))
    else
        echo "ok   $name  $summary"
    fi
done
rm -rf "$OUT"
echo "$count effects, $fail failed"
[ $count -gt 0 ] && [ $fail -eq 0 ]
