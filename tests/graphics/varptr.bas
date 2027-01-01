' DRAW with X + VARPTR$(string) and = + VARPTR$(number)
DEFINT A-Z
LOAD "show.inc.bas"
SCREEN 13
side = 4: colour = 9
box$ = "R=" + VARPTR$(side) + " D=" + VARPTR$(side) + " L=" + VARPTR$(side) + " U=" + VARPTR$(side)
DRAW "BM1,1 C=" + VARPTR$(colour) + " X" + VARPTR$(box$)
DRAW "BM8,1 C2 X" + VARPTR$(box$) + "BM10,3 C4 R0"
Show 0, 0, 13, 6
ON ERROR GOTO Failed
DRAW "R" + VARPTR$(side)
DRAW "X" + VARPTR$(side)
END
Failed:
PRINT "error"; ERR
RESUME NEXT
