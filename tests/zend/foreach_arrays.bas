' FOREACH over BASIC arrays (designs/FOREACH.md): keys are the
' subscripts, the loop walks a snapshot in row-major order.
DECLARE SUB Total (a#())
DECLARE SUB Keys (a#())

TYPE Account
    owner AS STRING * 6
    balance AS DOUBLE
END TYPE

OPTION BASE 1
DIM names$(3)
names$(1) = "Ann": names$(2) = "Bob": names$(3) = "Cy"
FOREACH n$ IN names$()
    PRINT n$; " ";
NEXT
PRINT
FOR EACH i%, n$ IN names$()
    PRINT i%; n$
NEXT n$

' Explicit bounds and two dimensions
DIM grid#(-1 TO 0, 2 TO 4)
grid#(0, 3) = 7
FOREACH row%, col%, cell# IN grid#()
    PRINT row%; col%; cell#
NEXT

' Fixed-length strings and records
DIM tags(2) AS STRING * 3
tags(1) = "abcdef": tags(2) = "x"
FOREACH t$ IN tags()
    PRINT "["; t$; "]";
NEXT
PRINT
DIM accounts(3) AS Account
accounts(1).owner = "Ann": accounts(1).balance = 10.5
accounts(2).owner = "Bob": accounts(2).balance = 20
accounts(3).owner = "Cy": accounts(3).balance = 1.25
DIM acc AS Account
FOREACH acc IN accounts()
    sum# = sum# + acc.balance
    PRINT acc.owner; "|";
NEXT
PRINT sum#

' Targets can be array elements and record fields
DIM copy$(3)
FOREACH k%, copy$(4 - k%) IN names$()
NEXT
PRINT copy$(1); copy$(2); copy$(3)
DIM holder AS Account
FOREACH holder.balance IN grid#()
NEXT
PRINT holder.balance

' A snapshot: changes in the body do not affect the elements visited
FOREACH i%, n$ IN names$()
    names$(3) = "changed"
    PRINT n$; " ";
NEXT
PRINT names$(3)

' EXIT FOR, nested loops, an implicit array, GOTO out
FOREACH n$ IN names$()
    FOREACH v# IN grid#()
        IF v# > 0 THEN EXIT FOR
        cnt% = cnt% + 1
    NEXT
    IF n$ = "Bob" THEN EXIT FOR
NEXT
PRINT cnt%
implicit(2) = 5
FOREACH k%, v IN implicit()
    IF v > 0 THEN GOTO found
NEXT
found:
PRINT "found at"; k%

' Array parameters and dynamic arrays
REDIM dyn#(1 TO 4)
dyn#(2) = 1.5: dyn#(4) = 2.5
Total dyn#()
Keys dyn#()
ERASE dyn#
Total dyn#()
FOREACH v# IN dyn#()
    PRINT "not reached"
NEXT

' Wrong number of keys for a parameter: error 9
ON ERROR GOTO handler
REDIM two#(1 TO 2, 1 TO 2)
Keys two#()
PRINT "done"
END

handler:
PRINT "error"; ERR; ERR$
RESUME NEXT

SUB Keys (a#())
    FOREACH i%, v# IN a#()
        PRINT i%; v#;
    NEXT
    PRINT
END SUB

SUB Total (a#())
    FOREACH v# IN a#()
        t# = t# + v#
    NEXT
    PRINT "total"; t#
END SUB
