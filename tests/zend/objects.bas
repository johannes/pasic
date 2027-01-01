' METHOD and NEW (designs/METHOD.md)
LOAD "objects_lib.inc.php"
CONST CARTCLASS$ = \Shop\Cart::class

' Internal classes, fluent calls, static calls
d@ = NEW@("DateTime", "2024-05-06")
PRINT METHOD$(d@, "format", "Y-m-d")
PRINT METHOD$(METHOD@(d@, "modify", "+1 month"), "format", "D, Y-m-d")
METHOD d@, "setDate", 2000, 1, 2
PRINT METHOD$(d@, "FORMAT", "Y-m-d")        ' method names are case-insensitive
i@ = METHOD@("DateTimeImmutable", "createFromFormat", "Y-m-d", "2024-01-02")
PRINT METHOD$(i@, "format", "l")
o@ = NEW@("\ArrayObject", \EXPLODE@(",", "a,b,c"))
PRINT METHOD%(o@, "count")
ex@ = NEW@("InvalidArgumentException", "bad input", 42)
PRINT METHOD$(ex@, "getMessage"); METHOD%(ex@, "getCode")

' User classes: constructor arguments, computed class and method names
cart@ = NEW@(CARTCLASS$, "USD")
FOR i% = 1 TO 2
    METHOD cart@, "add", "item" + LTRIM$(STR$(i%)), i%, 1.25 * i%
NEXT
PRINT METHOD#(cart@, "total")
m$ = "total"
PRINT METHOD#(cart@, m$)
PRINT METHOD$(METHOD@(METHOD@(cart@, "add", "x", 1, 10), "add", "y", 1, 20), "total")
c$ = "shop\cart"
other@ = NEW@(c$)
PRINT METHOD%(c$, "created"); METHOD%("\Shop\Cart", "created")
PRINT METHOD$(cart@, "whatever", 1, "two")   ' __call

' @ variables may be bound by reference; whole arrays as PasicArray
METHOD cart@, "fill", names@
FOREACH n$ IN names@
    PRINT n$; " ";
NEXT
PRINT

' Results convert like PHP call results; the statement form discards them
METHOD cart@, "total"
total# = METHOD#(cart@, "total")
PRINT total#

' Errors
ON ERROR GOTO handler
total% = METHOD%(cart@, "total")
none@ = \TRIM@("not an object")
PRINT METHOD$(none@, "format")
PRINT METHOD$(d@, "noSuchMethod")
METHOD cart@, "secret"
s@ = NEW@("Shop\Strict", -1)
s@ = NEW@("Shop\Strict")
s@ = NEW@("Shop\Shape")
s@ = NEW@("NoSuchClass")
PRINT METHOD%("NoSuchClass", "x")
n% = METHOD%(d@, "format", "Y-m-d")
other@ = 0
PRINT "done"
END

handler:
PRINT "error"; ERR; ": "; ERR$
RESUME NEXT
