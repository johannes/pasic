' PSET, PRESET, LINE with B and BF, STEP, and line styles
DEFINT A-Z
LOAD "show.inc.bas"
SCREEN 13
PSET (0, 0), 1
PSET STEP(2, 0), 2
PRESET (1, 1)
LINE (0, 2)-(11, 2), 3
LINE (0, 3)-STEP(11, 0), 4, , &HAAAA
LINE (0, 4)-(5, 7), 5, B
LINE (7, 4)-(11, 7), 6, BF
LINE -(14, 10), 7
LINE (14, 0)-(13, 10)
Show 0, 0, 15, 10
