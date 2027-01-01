' ON ERROR forms, RETURN label, VARPTR$, DEF FN
ON ERROR RESUME NEXT
ON LOCAL ERROR GOTO Handler
ON LOCAL ERROR GOTO 0
ON LOCAL ERROR RESUME NEXT
GOSUB Sub1
Handler:
Sub1:
RETURN Handler
DRAW "X" + VARPTR$(a$)
DEF FNsq (x) = x * x
DEF FNmax% (a%, b%)
    IF a% > b% THEN FNmax% = a%: EXIT DEF
    FNmax% = b%
END DEF
