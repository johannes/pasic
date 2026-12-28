#!/bin/sh
# Downloads NIBBLES.BAS (Microsoft's QBasic 1.1 sample game) for the NIBBLES
# regression test. The program is copyrighted by Microsoft and is not part of
# this repository; it is stored next to this script and ignored by git.
#
# It also writes NIBBLES-TIMED.BAS, a copy that plays at the intended speed.
# NIBBLES waits between moves with an empty FOR loop, calibrated at the start
# by timing 1000 iterations with TIMER. On a fast machine that takes a few
# microseconds, the measurement is mostly noise, and the game runs several
# times too fast. The copy assumes a reference machine on which 1000
# iterations take 0.11 s (two TIMER ticks), and waits on TIMER for as long as
# the loop would take there: input speed 50 is 50 ms per move.
set -eu
dir=$(dirname "$0")
url=https://raw.githubusercontent.com/tangentstorm/tangentlabs/master/qbasic/NIBBLES.BAS
curl -fsSL "$url" -o "$dir/NIBBLES.BAS"
echo "saved $dir/NIBBLES.BAS"

# The file has CRLF line ends; the new lines get them too (awk's ORS).
LC_ALL=C awk '
BEGIN { ORS = "\r\n"; done = 0 }
{ sub(/\r$/, "") }
/^    startTime# = TIMER / { next }
/^    stopTime# = TIMER/ { next }
/^    FOR i# = 1 TO 1000: NEXT i#/ {
    print "    \047 Speed in delay-loop counts of a reference machine on which 1000"
    print "    \047 iterations take 0.11 s (two TIMER ticks), instead of measuring this one"
    done++; next
}
/^    speed = speed \* \.5 \/ \(stopTime# - startTime#\)/ {
    print "    speed = speed * .5 / .11"; done++; next
}
/^            FOR a# = 1 TO curSpeed: +NEXT a#/ {
    print "            \047 as long as curSpeed iterations of the reference machine take; the"
    print "            \047 second test ends the wait when TIMER wraps at midnight"
    print "            delayEnd# = TIMER + curSpeed * .00011"
    print "            DO WHILE TIMER < delayEnd# AND TIMER > delayEnd# - 1: LOOP"
    done++; next
}
{ print }
END { if (done != 3) { print "fetch.sh: NIBBLES.BAS has changed, not patched" > "/dev/stderr"; exit 1 } }
' "$dir/NIBBLES.BAS" > "$dir/NIBBLES-TIMED.BAS"
echo "saved $dir/NIBBLES-TIMED.BAS"
