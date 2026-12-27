#!/bin/sh
# Runs QBasic's MONEY.BAS under PASIC with scripted keystrokes, using the
# console capability in snapshot mode, and checks the screens it shows.
# Skipped (exit 77) unless tests/money/MONEY.BAS exists (see fetch.sh).
# usage: money_test.sh <php> <extension>
set -u
php=$1
ext=$2
src=$(dirname "$0")/MONEY.BAS
[ -f "$src" ] || { echo "MONEY.BAS not found; run tests/money/fetch.sh to enable this test"; exit 77; }

work=$(mktemp -d)
[ -n "${KEEP:-}" ] && echo "work dir: $work" || trap 'rm -rf "$work"' EXIT
cp "$src" "$work/money.bas"
cd "$work"

fail=0
# run <name> <printf keystrokes> [php args...]
run() {
    name=$1 keys=$2
    shift 2
    printf "$keys" | "$php" -n -d "extension=$ext" -d pasic.console=snapshot "$@" money.bas > "$name.out" 2>&1
    status=$?
    if [ $status -ne 0 ]; then
        echo "FAIL $name: exit $status"; tail -20 "$name.out"; fail=1
    fi
}
expect() {
    name=$1 text=$2
    if ! grep -qF -- "$text" "$name.out"; then
        echo "FAIL $name: missing \"$text\""; fail=1
    fi
}

R='\033[C' U='\033[A' D='\033[B' H='\033[H'
F2='\033OQ' F3='\033OR' F9='\033[20~'

# First start: money.dat does not exist (error 53 -> handler creates it).
run intro 'x'
expect intro 'A Personal Finance Manager written in'
expect intro 'Use arrow keys to navigate menu system'
[ -f money.dat ] || { echo "FAIL intro: money.dat not created"; fail=1; }

# Account editor, saved with F2 (sequential file).
run accounts "x${R}\r\rChecking\tMy checking account\tA\r${F2}"
expect accounts 'Account Editor'
grep -q 'My checking account' money.dat || { echo "FAIL accounts: not saved"; fail=1; }

# Transactions: random-access file with FIELD, LSET, MKD$/CVD, F9 insert,
# and scrolling through CALL ABSOLUTE (BIOS INT 10h).
keys="x${R}${R}\r\r"
i=1
# F9 inserts a blank row after the current one; the last entry is typed
# after the final insert, so MONEY writes the balance into the header record.
while [ $i -le 22 ]; do
    keys="$keys${H}01-01-26\t$i\tItem $i\t$i\r"
    [ $i -lt 22 ] && keys="$keys${F9}${D}"
    i=$((i + 1))
done
i=1
while [ $i -le 22 ]; do keys="$keys${U}"; i=$((i + 1)); done
run trans "$keys${F2}"
expect trans 'Transaction Editor: Checking'
expect trans '│01-01-26│22    │Item 22                  │     22.00│          │        253.00│'
expect trans '│01-01-26│1     │Item 1                   │      1.00│          │          1.00│'

# Report, printing without a printer: ON ERROR handler, RESUME NEXT in a SUB.
run report "x${R}${R}${R}\r\r${F3}\r ${F2}"
expect report '+$253.00'
expect report 'Printer not responding ... Press Space to continue'

# Printing to a file as LPT1.
run print "x${R}${R}${R}\r\r${F3}\r${F2}" -d pasic.lpt1=lpt1.txt
grep -q 'NET WORTH REPORT' lpt1.txt || { echo "FAIL print: no report in lpt1.txt"; fail=1; }

# Exit through the File menu.
run quit "x\r${U}\r"
expect quit 'Exit the Money Manager'

[ $fail -eq 0 ] && echo "MONEY.BAS: all scenarios passed"
exit $fail
