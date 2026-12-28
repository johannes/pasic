' FOREACH over PHP values without ON ERROR: PHP's FE_RESET/FE_FETCH/FE_FREE.
' Every way out of a loop releases its iterator.
LOAD "objects_lib.inc.php"
DECLARE SUB Leave (list@)
DECLARE FUNCTION FirstOver% (list@, limit%)
DECLARE SUB Jumps ()

list@ = \RANGE@(1, 5)
FOREACH k%, v% IN list@
    PRINT k%; v%;
NEXT
PRINT

' Nested loops, EXIT FOR from the inner loop
FOREACH a% IN \RANGE@(1, 3)
    FOREACH b% IN \RANGE@(1, 3)
        IF b% > a% THEN EXIT FOR
        PRINT a% * 10 + b%;
    NEXT
NEXT
PRINT

' EXIT DO out of two FOREACH loops
DO
    FOREACH a% IN \RANGE@(1, 3)
        FOREACH b% IN \RANGE@(1, 3)
            IF a% = 2 AND b% = 2 THEN EXIT DO
            PRINT a%; b%; "|";
        NEXT
    NEXT
LOOP
PRINT

' GOTO out of nested loops, and back to before them (the loops restart)
pass% = 0
again:
pass% = pass% + 1
FOREACH a% IN \RANGE@(1, 3)
    FOREACH s$ IN \EXPLODE@(",", "x,y,z")
        IF s$ = "y" THEN
            IF pass% < 3 THEN GOTO again
            GOTO done
        END IF
    NEXT
NEXT
done:
PRINT "passes:"; pass%

' ON GOTO out of a loop; GOSUB from inside loops (in a SUB of its own: there
' the iterators live in variables)
Jumps

' EXIT SUB and EXIT FUNCTION inside loops; generators; IteratorAggregate
Leave \RANGE@(1, 10)
PRINT FirstOver%(\RANGE@(1, 10), 6)
FOREACH k$, v% IN \Shop\countdown@(3)
    PRINT k$; v%;
NEXT
PRINT
cart@ = NEW@("Shop\Cart")
METHOD cart@, "add", "apple", 3, 0.5
FOREACH item$, info@ IN cart@
    PRINT item$; \COUNT%(info@)
NEXT
cart@ = 0

' Many runs of the same loop, left early each time
FOR i% = 1 TO 1000
    FOREACH v% IN list@
        IF v% = 2 THEN EXIT FOR
    NEXT
NEXT
PRINT "done"

' An iterator that throws: the uncaught exception ends the program
FOREACH n% IN \Shop\failing@()
    PRINT n%
NEXT
END


SUB Leave (list@)
    FOREACH v% IN list@
        IF v% = 3 THEN EXIT SUB
        PRINT v%;
    NEXT
    PRINT "not reached"
END SUB

FUNCTION FirstOver% (list@, limit%)
    FOREACH v% IN list@
        FOREACH w% IN list@
            IF v% * w% > limit% THEN FirstOver% = v% * w%: EXIT FUNCTION
        NEXT
    NEXT
END FUNCTION

SUB Jumps
FOREACH n% IN \RANGE@(1, 4)
    ON n% GOSUB one, two
    ON n% - 2 GOTO three, four
NEXT
three:
PRINT "three"
FOREACH n% IN \RANGE@(1, 2)
    GOSUB one
NEXT
EXIT SUB
one:
PRINT "one"
RETURN
two:
PRINT "two"
RETURN
four:
PRINT "four"
END SUB
