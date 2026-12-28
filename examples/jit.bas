' Integer and floating-point arithmetic in a hot loop, to see the JIT work:
'
'   ./pasic-run -d opcache.jit=off examples/jit.bas       (interpreted)
'   ./pasic-run examples/jit.bas                          (tracing JIT)
'
' PRINTs only results, so the output is the same either way; set JITINFO
' in the environment to also print timings and the JIT's buffer use.
DEFINT A-Z
DECLARE FUNCTION Collatz& (n&)

start# = TIMER
total& = 0
FOR i& = 1 TO 300000
    total& = total& + Collatz&(i&)
NEXT
PRINT "Collatz steps for 1..300000:"; total&

x# = 0
FOR i& = 1 TO 2000000
    x# = x# + 1# / (i& * i&)
NEXT
PRINT USING "Sum of 1/n^2: #.##########"; x#
elapsed# = TIMER - start#

IF ENVIRON$("JITINFO") <> "" THEN
    PRINT USING "Time: ##.### s"; elapsed#
    status@ = \OPCACHE_GET_STATUS@(0)
    IF \IS_ARRAY%(status@) THEN
        FOREACH k$, v@ IN status@
            IF k$ = "jit" THEN
                FOREACH name$, value$ IN v@
                    PRINT "  jit "; name$; ": "; value$
                NEXT
            END IF
        NEXT
    ELSE
        PRINT "  opcache is not enabled"
    END IF
END IF

FUNCTION Collatz& (n&)
    m& = n&    ' arguments are by reference: leave the caller's n& alone
    steps& = 0
    DO WHILE m& <> 1
        IF m& MOD 2 = 0 THEN m& = m& \ 2 ELSE m& = 3 * m& + 1
        steps& = steps& + 1
    LOOP
    Collatz& = steps&
END FUNCTION
