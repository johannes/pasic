' A PASIC library, used from PHP by examples/call_basic.php.
' Every SUB and FUNCTION is a PHP function pasic\<name>.
DECLARE FUNCTION Area# (w#, h#)
DECLARE FUNCTION Label$ (w#, h#)
DECLARE FUNCTION Fib& (n%)
DECLARE SUB Grow (w#, h#, factor#)
DECLARE SUB Banner (text$)

FUNCTION Area# (w#, h#)
    Area# = w# * h#
END FUNCTION

FUNCTION Label$ (w#, h#)
    Label$ = LTRIM$(STR$(w#)) + " x" + STR$(h#) + " =" + STR$(Area#(w#, h#))
END FUNCTION

FUNCTION Fib& (n%)
    a& = 0: b& = 1
    FOR i% = 1 TO n%
        t& = a& + b&: a& = b&: b& = t&
    NEXT
    Fib& = a&
END FUNCTION

' Arguments are by reference: Grow changes the caller's variables.
SUB Grow (w#, h#, factor#)
    w# = w# * factor#
    h# = h# * factor#
END SUB

SUB Banner (text$)
    PRINT STRING$(LEN(text$) + 4, "*")
    PRINT "* "; text$; " *"
    PRINT STRING$(LEN(text$) + 4, "*")
END SUB
