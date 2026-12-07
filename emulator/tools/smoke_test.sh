#!/usr/bin/env bash
# FunBox emulator smoke test: run every built effect with fbrender and check that
# it boots, stops cleanly, and gives finite, non-silent output.
#   tools/smoke_test.sh <build dir>
set -u
BUILD=${1:-build}
OUT=$(mktemp -d)
FBRENDER="$BUILD/fbrender"
[ -x "$FBRENDER" ] || FBRENDER="$BUILD/fbrender.exe"

KNOWN_FILE="$(dirname "$0")/known_failures.txt"
known_reason() { [ -f "$KNOWN_FILE" ] && grep -v '^#' "$KNOWN_FILE" | awk -v n="$1" '$1==n {$1=""; print substr($0,2)}'; }

fail=0
known=0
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
    reason=$(known_reason "$name")
    if [ $code -ne 0 ] || ! echo "$summary" | grep -q 'stopped 1'; then
        if [ -n "$reason" ]; then
            echo "KNOWN $name (exit $code): $reason"
            known=$((known + 1))
        else
            echo "FAIL $name (exit $code)"
            echo "$log" | sed 's/^/    /'
            fail=$((fail + 1))
        fi
    else
        echo "ok   $name  $summary${reason:+  (listed as known failure, but passes)}"
    fi
done
rm -rf "$OUT"
echo "$count effects, $fail failed, $known known failures"
[ $count -gt 0 ] && [ $fail -eq 0 ]
