' PASIC procedures are PHP functions. This program defines a few SUBs and
' FUNCTIONs, then looks itself up with PHP's Reflection API: the functions
' exist, with their parameters (by reference, as in QuickBASIC), file, and
' lines. PHP names them pasic\p<hash of the file>\<name>, lower case, with
' the type suffix, so they cannot collide with PHP functions.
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

' The PHP name of a procedure of this program: search the user functions
' for one ending in \<name>, lower case.
FUNCTION Find$ (name$)
    Find$ = ""
    FOREACH group$, names@ IN \GET_DEFINED_FUNCTIONS@()
        IF group$ = "user" THEN
            FOREACH f$ IN names@
                IF \STR_STARTS_WITH%(f$, "pasic\") AND \STR_ENDS_WITH%(f$, "\" + LCASE$(name$)) THEN
                    IF \FUNCTION_EXISTS%(f$) THEN Find$ = f$
                END IF
            NEXT
        END IF
    NEXT
END FUNCTION

SUB Describe (fn@)
    PRINT METHOD$(fn@, "getShortName"); "(";
    first% = -1
    FOREACH p@ IN METHOD@(fn@, "getParameters")
        IF NOT first% THEN PRINT ", ";
        IF METHOD%(p@, "isPassedByReference") THEN PRINT "&";
        PRINT METHOD$(p@, "getName");
        first% = 0
    NEXT
    PRINT ")";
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
