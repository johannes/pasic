' Graphics errors: modes PASIC does not have, drawing in text mode, bad
' attributes
DEFINT A-Z
ON ERROR GOTO Failed
SCREEN 10
PSET (1, 1), 1
SCREEN 13
PSET (1, 1), 300
PALETTE 1, 99999999
SCREEN 2
COLOR 1
PRINT POINT(700, 700)
DRAW "X"
PRINT "done"
END
Failed:
PRINT "error"; ERR
RESUME NEXT
