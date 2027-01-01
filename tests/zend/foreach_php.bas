' FOREACH over PHP values (designs/FOREACH.md)
LOAD "objects_lib.inc.php"

' Arrays: lists, string keys, nested values kept opaque
FOREACH word$ IN \EXPLODE@(" ", "the quick brown fox")
    PRINT UCASE$(word$); " ";
NEXT
PRINT
q$ = CHR$(34)
json$ = "{" + q$ + "ann" + q$ + ": 12, " + q$ + "bob" + q$ + ": 7.5, " + q$ + "cy" + q$ + ": null, " + q$ + "dee" + q$ + ": true}"
scores@ = \JSON_DECODE@(json$, -1)
FOREACH name$, points# IN scores@
    PRINT name$; points#
NEXT
rows@ = \JSON_DECODE@("[[1, " + q$ + "a" + q$ + "], [2, " + q$ + "b" + q$ + "]]", -1)
FOREACH i%, row@ IN rows@
    FOREACH cell$ IN row@
        PRINT i%; cell$;
    NEXT
    PRINT
NEXT

' Generators, IteratorAggregate, ArrayIterator, PasicArray
FOREACH k$, v% IN \Shop\countdown@(3)
    PRINT k$; v%;
NEXT
PRINT
cart@ = NEW@("Shop\Cart")
METHOD cart@, "add", "apple", 3, 0.5
METHOD cart@, "add", "pear", 1, 2
FOREACH item$, info@ IN cart@
    FOREACH field$, value# IN info@
        PRINT item$; " "; field$; value#
    NEXT
NEXT
DIM primes%(1 TO 4)
primes%(1) = 2: primes%(2) = 3: primes%(3) = 5: primes%(4) = 7
PRINT \Shop\sum_array#(primes%())
FOREACH s%, p% IN NEW@("ArrayIterator", \RANGE@(10, 12))
    PRINT s%; p%;
NEXT
PRINT

' The source is evaluated once; the array is a snapshot
list@ = \EXPLODE@(",", "a,b")
FOREACH x$ IN list@
    list@ = \EXPLODE@(",", "changed")
    PRINT x$;
NEXT
PRINT

' Empty arrays, EXIT FOR, conversions
FOREACH x$ IN \EXPLODE@(",", "")
    PRINT "["; x$; "]"
NEXT
FOREACH n% IN \RANGE@(1, 100)
    IF n% > 3 THEN EXIT FOR
    PRINT n%;
NEXT
PRINT

' Errors: a non-iterable value, a failed conversion, a throwing generator
ON ERROR GOTO handler
none@ = \TRIM@("x")
FOREACH x$ IN none@
NEXT
FOREACH n% IN \EXPLODE@(",", "1,x,3")
    PRINT n%;
NEXT
PRINT
FOREACH n% IN \Shop\failing@()
    PRINT n%
NEXT
FOREACH n% IN NEW@("Shop\Shape")
NEXT
PRINT "done"
END

handler:
PRINT "error"; ERR; ": "; ERR$
RESUME NEXT
