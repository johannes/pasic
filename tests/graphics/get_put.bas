' Graphics GET and PUT with an array, and the PUT verbs
DEFINT A-Z
LOAD "show.inc.bas"
SCREEN 13
LINE (0, 0)-(3, 1), 3, BF
PSET (1, 1), 5
DIM sprite(1 TO 10)
GET (0, 0)-(3, 1), sprite
PRINT sprite(1); sprite(2); HEX$(sprite(3)); " "; HEX$(sprite(4))
PUT (6, 0), sprite
PUT (6, 3), sprite, PSET
LINE (12, 0)-(15, 1), 6, BF
PUT (12, 0), sprite, AND
LINE (0, 3)-(3, 4), 8, BF
PUT (0, 3), sprite(1), OR
LINE (12, 3)-(15, 4), 1, BF
PUT (12, 3), sprite, XOR
PUT (12, 3), sprite, XOR
Show 0, 0, 15, 4
PRINT
SCREEN 1
LINE (0, 0)-(4, 0), 2
PSET (2, 0), 3
DIM small&(4)
GET (0, 0)-(4, 0), small&(2)
PRINT HEX$(small&(2)); " "; HEX$(small&(3))
PUT (0, 2), small&(2), PRESET
Show 0, 0, 4, 2
ON ERROR GOTO Failed
DIM tiny(1)
GET (0, 0)-(30, 30), tiny
END
Failed:
PRINT "error"; ERR
RESUME NEXT
