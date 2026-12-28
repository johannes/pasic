' Included by names.php: SUB Hello clashes with names_a.inc.bas
DECLARE SUB Hello (who$)
PRINT "not reached"

SUB Hello (who$)
    PRINT "Hi, "; who$
END SUB
