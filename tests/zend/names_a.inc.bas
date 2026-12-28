' Included by names.php
DECLARE SUB Hello (who$)
DECLARE FUNCTION Twice% (n%)
DECLARE SUB Both (a%, a$)
Hello "from names_a"

SUB Hello (who$)
    PRINT "Hello, "; who$
END SUB

FUNCTION Twice% (n%)
    Twice% = 2 * n%
END FUNCTION

' A% and A$ are two PASIC variables, but PHP has one $a: the second is $a2.
SUB Both (a%, a$)
    a% = a% + 1
    a$ = a$ + "!"
END SUB
