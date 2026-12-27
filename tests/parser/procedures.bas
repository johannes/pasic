DECLARE FUNCTION Fact# (n#)
DECLARE SUB Greet (name$)
DECLARE SUB Fill (a%(), count%)
DIM SHARED Total#
CALL Greet("World")
Greet "World"
Fill Values%(), 10
CALL Fill(Values%(), (N%))
ResetAll
PRINT Fact#(5)

FUNCTION Fact# (n#)
    IF n# <= 1 THEN Fact# = 1: EXIT FUNCTION
    Fact# = n# * Fact#(n# - 1)
END FUNCTION

SUB Greet (name$)
    SHARED Greeting$
    PRINT Greeting$; name$
END SUB

SUB Fill (a%(), count%)
    STATIC calls%
    calls% = calls% + 1
    FOR i% = 0 TO count%
        a%(i%) = i%
    NEXT
    IF count% = 0 THEN EXIT SUB
END SUB

SUB Counter STATIC
    n% = n% + 1
END SUB

SUB ResetAll ()
END SUB
