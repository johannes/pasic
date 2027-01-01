' CONST arithmetic, RETURN label, ON ERROR RESUME NEXT, ON LOCAL ERROR
CONST COLS = 40, ROWS = COLS \ 2, AREA& = COLS * ROWS
CONST HALF# = 1 / 2, NAME$ = "PA" + "SIC", BIG = 2 ^ 10, MASK = &HFF AND NOT 15
CONST TRUE = -1, FALSE = NOT TRUE, LESS = 1 < 2, SAME = "a" = "a"
PRINT COLS; ROWS; AREA&; HALF#; NAME$; BIG; MASK; FALSE; LESS; SAME

' DEF FN: one line and block forms; other variables are the module's
DEF FNsq (x) = x * x
DEF FNpi# = 3.14159
DIM table(3)
table(2) = 20
DEF FNclamp% (v%, lo%, hi%)
    calls = calls + 1
    IF v% < lo% THEN FNclamp% = lo%: EXIT DEF
    FNclamp% = v%
    IF v% > hi% THEN FNclamp% = hi%
    x = 99
END DEF
DEF FNlabel$ (n) = "item" + STR$(n) + STR$(table(2))
x = 5
PRINT FNsq(3); FNpi#; FNclamp%(-4, 0, 10); FNclamp%(50, 0, 10); FNclamp%(7, 0, 10); calls; x
PRINT FNlabel$(2)

' RETURN label
GOSUB Sub1
PRINT "not reached"
Back:
PRINT "back at label"
GOSUB Sub2
PRINT "after normal return"

' ON ERROR RESUME NEXT at module level: ERR stays set
ON ERROR RESUME NEXT
x = 1 / 0
PRINT "resumed, ERR ="; ERR
ERROR 5: PRINT "same line"; ERR
Fails
PRINT "after SUB, ERR ="; ERR
ON ERROR GOTO 0

PRINT Safe(4); Safe(0)
Retry
Skips
ON ERROR GOTO Outer
Nested
Unhandled
PRINT "end"
END

Sub1:
RETURN Back
Sub2:
RETURN
Outer:
PRINT "module handler got"; ERR
RESUME NEXT

SUB Fails
    PRINT "in SUB"
    ERROR 7
    PRINT "SUB continues"
END SUB

FUNCTION Safe (d)
    ON LOCAL ERROR GOTO Bad
    Safe = 100 / d
    EXIT FUNCTION
Bad:
    PRINT "local handler:"; ERR;
    Safe = -1
    RESUME NEXT
END FUNCTION

SUB Retry
    ON LOCAL ERROR GOTO Again
    v = 10 / denom
    PRINT "retried:"; v; "ERR ="; ERR
    EXIT SUB
Again:
    PRINT "retry"; ERR
    denom = 4
    RESUME
END SUB

SUB Skips
    ON ERROR RESUME NEXT
    a = 1: ERROR 9: b = 2
    PRINT "skipped to"; b; ERR
    ON LOCAL ERROR GOTO 0
    ON LOCAL ERROR GOTO Done
    ERROR 52
    PRINT "not reached"
Done:
    RESUME Leave
    PRINT "not reached"
Leave:
    PRINT "RESUME label"; ERR
END SUB

SUB Nested
    ON LOCAL ERROR GOTO Handler
    ERROR 11
    PRINT "nested done"
    EXIT SUB
Handler:
    PRINT "handler"; ERR
    ON LOCAL ERROR GOTO 0
END SUB

SUB Unhandled
    ON LOCAL ERROR GOTO 0
    ERROR 13
    PRINT "after the module handler"
END SUB
