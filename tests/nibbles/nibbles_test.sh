#!/bin/sh
# Runs QBasic's NIBBLES.BAS under PASIC with scripted keystrokes, using the
# console capability in snapshot mode, and checks the screens it shows and the
# music it plays (recorded to a WAV file). Covers PLAY, SUB ... STATIC,
# INPUT on the console, COLOR, and the half-block 80x50 playing field.
# Skipped (exit 77) unless tests/nibbles/NIBBLES.BAS exists (see fetch.sh).
# usage: nibbles_test.sh <php> <extension>
set -u
php=$1
ext=$2
src=$(dirname "$0")/NIBBLES.BAS
[ -f "$src" ] || { echo "NIBBLES.BAS not found; run tests/nibbles/fetch.sh to enable this test"; exit 77; }

work=$(mktemp -d)
[ -n "${KEEP:-}" ] && echo "work dir: $work" || trap 'rm -rf "$work"' EXIT
cp "$src" "$work/nibbles.bas"
cd "$work"

fail=0
run() {
    name=$1 keys=$2
    shift 2
    # Input stays open for a few seconds after the keys: at the end of input
    # the program ends, and the snakes need time to crash.
    { printf "$keys"; sleep 4; } | timeout 60 "$php" -n -d "extension=$ext" -d pasic.console=snapshot \
        -d "pasic.audio=$name.wav" "$@" nibbles.bas > "$name.out" 2>&1
    status=$?
    if [ $status -ne 0 ]; then
        echo "FAIL $name: exit $status"; tail -20 "$name.out"; fail=1
    fi
}
expect() {
    if ! grep -qF -- "$2" "$1.out"; then echo "FAIL $1: missing \"$2\""; fail=1; fi
}
# Seconds of audio in a 22050 Hz 16-bit mono WAV file.
seconds() { echo $(( ($(wc -c < "$1.wav") - 44) / 44100 )); }

# One player: intro (PLAY), the INPUT questions, level 1, the snake runs
# into the wall and dies (PLAY), then the end of input ends the program.
run one 'x1\r90\rN\rC\r '
expect one 'Q B a s i c   N i b b l e s'
expect one 'How many players (1 or 2)? 1'
expect one 'Monochrome or color monitor (M or C)? C'
expect one 'Level 1,  Push Space'
expect one 'Sammy Dies! Push Space! --->'
expect one 'SAMMY-->  Lives: 4'
[ "$(seconds one)" -ge 3 ] || { echo "FAIL one: expected at least 3 s of music, got $(seconds one)"; fail=1; }

# Invalid answers are asked again; two players on a monochrome monitor.
run two 'x3\r2\r0\r90\rx\rY\rM\r '
expect two '<---- Jake Dies! Push Space'
expect two 'Lives: 4  <--JAKE'

[ $fail -eq 0 ] && echo "NIBBLES.BAS: all scenarios passed"
exit $fail
