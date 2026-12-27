' PHP interop: \ calls, @ values, constants, superglobals, LOAD, PasicArray.
LOAD "interop_lib.inc.php"
LOAD "interop_procs.inc.bas"
LOAD "interop_procs.inc.bas"   ' loaded once
LOAD "interop_ns.inc.php"

PRINT \STRLEN%("Hello"); \STR_REPEAT$("ab", 3); \SQRT#(2) > 1.41
PRINT \STRPOS%("abc", "z"); \IS_NUMERIC%("12"); \INTDIV%(7, 2)
\PRINTF("%05.1f|%s" + CHR$(10), 3.14159, "printf")

CONST MAXINT& = \PHP_INT_MAX
CONST EOL$ = \PHP_EOL
CONST GREET$ = \GREETING
PRINT MAXINT&; LEN(EOL$); GREET$

' Class constants: \Class::NAME, namespaced classes, ::class
CONST AS_PROPS% = \ArrayObject::ARRAY_AS_PROPS
CONST ATOM$ = \DateTimeInterface::ATOM
CONST SIDES% = \InteropShape::SIDES
CONST SHAPE$ = \interopshape::LABEL      ' class names are case-insensitive
CONST LEVEL% = \Interop\Lib\Config::LEVEL
CONST RATIO# = \Interop\Lib\Config::RATIO
CONST CLASSNAME$ = \Interop\Lib\Config::class
PRINT AS_PROPS%; ATOM$; SIDES%; SHAPE$; LEVEL%; RATIO#; " "; CLASSNAME$

o@ = \INTEROP_COUNTER@()
PRINT \INTEROP_COUNT%(o@); \GET_CLASS$(o@)
list@ = \EXPLODE@(",", "a,b")
\INTEROP_APPEND(list@, "c")
PRINT \IMPLODE$("+", list@); \COUNT%(list@)
n$ = \JSON_ENCODE$(list@)
PRINT n$
x% = \INTVAL@("42")
PRINT x% + 1

DIM a#(1 TO 4)
FOR i = 1 TO 4: a#(i) = i / 2: NEXT
PRINT \INTEROP_SUM#(a#())
\INTEROP_FILL(a#())
PRINT a#(1); a#(2); a#(3); a#(4)
DIM g$(1 TO 2, 1 TO 2)
g$(1, 1) = "a": g$(1, 2) = "b"
PRINT \INTEROP_GRID$(g$())
PRINT g$(2, 1)

PRINT GLOBAL$("interop_global"); "|"; GLOBAL$("missing", "dflt"); "|"; GLOBAL%("missing"); "|"
PRINT ENVIRON$("PASIC_TEST_VAR"); ENVIRON%("PASIC_TEST_NUM") + 1; ENVIRON#("PASIC_EMPTY", 2.5)
PRINT LEFT$(ENVIRON$(1), 0); "["; COMMAND$; "]"
PRINT SERVER%("argc"); LEN(SERVER$("SCRIPT_NAME")) > 0; GET$("q", "none")

PRINT Twice(21); LIBVERSION$
Shout "loaded"

ON ERROR GOTO Trap
\INTEROP_FAIL
y% = \SQRT%(2)
y% = \STRLEN%(o@)
PRINT GLOBAL%("interop_global")
LOAD "no_such_file.php"
CONST NOSUCH% = \InteropShape::MISSING
PRINT NOSUCH%
CONST HEARTS$ = \Interop\Lib\Suit::Hearts
PRINT HEARTS$
z@ = \NO_SUCH_FUNCTION@()
PRINT "done"
END

Trap:
PRINT "ERR"; ERR; ERR$
RESUME NEXT
