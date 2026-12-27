' ON ERROR GOTO with RESUME, RESUME NEXT, RESUME label, errors in SUBs
DECLARE SUB Risky (n%)
ON ERROR GOTO Handler
PRINT "start"
x = 1 / 0
PRINT "after division"
ERROR 62
PRINT "after error 62"
Risky 1
PRINT "after Risky"
tries = 0
y% = 10 \ tries
PRINT "y% ="; y%
ERROR 200
PRINT "unreached"
Done:
PRINT "done"
ON ERROR GOTO 0
ERROR 9

Handler:
    PRINT "error"; ERR; "at line"; ERL
    SELECT CASE ERR
        CASE 11
            IF tries = 0 THEN tries = 5: RESUME
            RESUME NEXT
        CASE 200: RESUME Done
        CASE ELSE: RESUME NEXT
    END SELECT

SUB Risky (n%)
    DIM a(3)
    PRINT "risky"
    a(n% + 10) = 1
    PRINT "risky continues"
END SUB
