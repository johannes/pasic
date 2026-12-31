' IPRINT: text drawn into the graphics screen; PRINT stays on the console
DEFINT A-Z
LOAD "show.inc.bas"
SCREEN 13
COLOR 14
IPRINT "Hi";
IPRINT "!"
COLOR 2
IPRINT (20, 0), CHR$(219)
IPRINT USING "##"; 7
PRINT "console"
Show 0, 0, 31, 15
SCREEN 12
IPRINT STEP(0, 0), "A"
Show 0, 0, 7, 15
