' SUB/FUNCTION, by-reference arguments, SHARED, STATIC-free locals, GOSUB
DECLARE SUB Swap2 (a%, b%)
DECLARE FUNCTION Fact# (n%)
DECLARE FUNCTION Trim$ (s$)
DECLARE SUB Fill (arr%(), v%)
DIM SHARED total AS INTEGER
DIM nums%(1 TO 5)

x% = 1: y% = 2
Swap2 x%, y%
PRINT x%; y%
Swap2 (x%), y%          ' parenthesized: by value
PRINT x%; y%
PRINT Fact#(10)
PRINT "["; Trim$("  hi  "); "]"
Fill nums%(), 7
PRINT nums%(1); nums%(5); total
GOSUB Sub1
PRINT "back"
FOR i = 1 TO 3: GOSUB Twice: NEXT
END

Sub1:
    PRINT "in gosub"
    RETURN
Twice:
    PRINT i * 2;
    IF i = 3 THEN PRINT
    RETURN

SUB Swap2 (a%, b%)
    t% = a%: a% = b%: b% = t%
END SUB

FUNCTION Fact# (n%)
    IF n% <= 1 THEN Fact# = 1: EXIT FUNCTION
    Fact# = n% * Fact#(n% - 1)
END FUNCTION

FUNCTION Trim$ (s$)
    Trim$ = LTRIM$(RTRIM$(s$))
END FUNCTION

SUB Fill (arr%(), v%)
    FOR i = LBOUND(arr%) TO UBOUND(arr%)
        arr%(i) = v% + i
        total = total + 1
    NEXT
END SUB
