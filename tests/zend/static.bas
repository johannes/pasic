' STATIC variables keep their values between calls.
DECLARE SUB Bump ()
DECLARE SUB Count ()
DECLARE FUNCTION Total% (n%)
FOR i = 1 TO 3: Bump: NEXT
FOR i = 1 TO 3: Count: NEXT
PRINT Total%(5); Total%(7)
n = 99: Bump
PRINT "module n ="; n

SUB Bump STATIC
    ' Every local is static, including arrays and records.
    DIM hist(1 TO 3)
    calls = calls + 1
    IF calls <= 3 THEN hist(calls) = calls * 10
    PRINT "Bump"; calls; hist(1); hist(2); hist(3)
END SUB

SUB Count
    STATIC k%, seen$
    j% = j% + 1
    k% = k% + 1
    seen$ = seen$ + "x"
    PRINT "Count"; j%; k%; seen$
END SUB

FUNCTION Total% (n%) STATIC
    sum% = sum% + n%
    Total% = sum%
END FUNCTION
