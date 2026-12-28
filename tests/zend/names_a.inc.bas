' Included by names.php
DECLARE SUB Hello (who$)
DECLARE FUNCTION Twice% (n%)
Hello "from names_a"

SUB Hello (who$)
    PRINT "Hello, "; who$
END SUB

FUNCTION Twice% (n%)
    Twice% = 2 * n%
END FUNCTION
