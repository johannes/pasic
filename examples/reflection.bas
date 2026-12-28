' PASIC procedures are PHP functions. This program defines a few SUBs and
' FUNCTIONs, then looks itself up with PHP's Reflection API: the functions
' exist, with their parameters (by reference, as in QuickBASIC), file, and
' lines. PHP names them pasic\<name>, lower case, without the type suffix
' (Twice% is pasic\twice): predictable, callable from PHP code, and unable
' to collide with PHP's own functions. A FUNCTION's suffix is its PHP
' return type.
'
'   php -d extension=pasic.so examples/reflection.bas

DECLARE FUNCTION Twice% (n%)
DECLARE FUNCTION Greeting$ (who$, times%)
DECLARE FUNCTION Average# (values#())
DECLARE SUB Hello (who$)
DECLARE SUB Swap2 (a%, b%)
DECLARE FUNCTION Find$ (name$)
DECLARE SUB Describe (fn@)

' Use them once, so we know they work
Hello "reflection"
x% = 3: y% = 4
Swap2 x%, y%
PRINT Greeting$("PHP", Twice%(1)); x%; y%
PRINT

' The procedures we expect PHP to know
DATA Twice%, Greeting$, Average#, Hello, Swap2, Find$, Describe, NoSuchSub
DO
    READ name$
    full$ = Find$(name$)
    IF full$ = "" THEN
        PRINT name$; ": not a PHP function"
    ELSE
        Describe NEW@("ReflectionFunction", full$)
    END IF
LOOP UNTIL name$ = "NoSuchSub"
END

' The PHP name of a procedure: pasic\<name>, lower case, without the
' suffix. PHP's function names are case-insensitive anyway.
FUNCTION Find$ (name$)
    n$ = LCASE$(name$)
    IF INSTR("%&!#$", RIGHT$(n$, 1)) THEN n$ = LEFT$(n$, LEN(n$) - 1)
    full$ = "pasic\" + n$
    IF \FUNCTION_EXISTS%(full$) THEN Find$ = full$ ELSE Find$ = ""
END FUNCTION

SUB Describe (fn@)
    PRINT METHOD$(fn@, "getName"); "(";
    first% = -1
    FOREACH p@ IN METHOD@(fn@, "getParameters")
        IF NOT first% THEN PRINT ", ";
        IF METHOD%(p@, "isPassedByReference") THEN PRINT "&";
        PRINT "$"; METHOD$(p@, "getName");
        first% = 0
    NEXT
    PRINT ")";
    IF METHOD%(fn@, "hasReturnType") THEN PRINT ": "; \STRVAL$(METHOD@(fn@, "getReturnType"));
    PRINT " in "; \BASENAME$(METHOD$(fn@, "getFileName"));
    PRINT " lines"; METHOD%(fn@, "getStartLine"); "to"; METHOD%(fn@, "getEndLine")
END SUB

FUNCTION Twice% (n%)
    Twice% = 2 * n%
END FUNCTION

FUNCTION Greeting$ (who$, times%)
    Greeting$ = "Hello " + who$ + STRING$(times%, "!")
END FUNCTION

FUNCTION Average# (values#())
    FOREACH v# IN values#()
        total# = total# + v#
        n% = n% + 1
    NEXT
    IF n% THEN Average# = total# / n%
END FUNCTION

SUB Hello (who$)
    PRINT "Hello, "; who$
END SUB

SUB Swap2 (a%, b%)
    SWAP a%, b%
END SUB
