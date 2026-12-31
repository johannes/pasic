' CIRCLE, arcs, aspect, and PAINT with a colour, a border, and a tile
DEFINT A-Z
LOAD "show.inc.bas"
SCREEN 13
CIRCLE (6, 6), 5, 2
PAINT (6, 6), 4, 2
Show 0, 0, 12, 12
PRINT
CLS
CIRCLE (10, 4), 8, 3, , , 0.4
Show 0, 0, 20, 8
PRINT
CLS
CONST PI = 3.141593
CIRCLE (6, 6), 5, 1, 0, PI
CIRCLE (6, 6), 3, 2, -PI, -PI / 2
Show 0, 0, 12, 12
PRINT
SCREEN 12
LINE (0, 0)-(9, 5), 15, B
PAINT (1, 1), CHR$(&HAA) + CHR$(0) + CHR$(0) + CHR$(0) + CHR$(&H55) + CHR$(0) + CHR$(0) + CHR$(0), 15
Show 0, 0, 9, 5
