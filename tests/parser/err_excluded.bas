SHELL "dir"
DEF FNsq(x) = x * x
ON ERROR GOSUB Handler
ON TIMER(1) GOSUB Tick
SLEEP 1
BLOAD "x", 0
