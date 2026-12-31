SHELL "dir"
DEF FNsq(x) = x * x
ON ERROR GOSUB Handler
ON TIMER(1) GOSUB Tick
BLOAD "x", 0
