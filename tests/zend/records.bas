' TYPE records, arrays of records, fixed-length strings, REDIM, 2-D arrays
DEFINT A-Z
TYPE Point
    x AS INTEGER
    y AS DOUBLE
    tag AS STRING * 4
END TYPE
DIM p AS Point, pts(1 TO 3) AS Point
DIM grid(2, 3)
p.x = 3: p.y = 1.5: p.tag = "abcdef"
PRINT p.x; p.y; "["; p.tag; "]"
pts(2) = p
pts(2).x = 9
PRINT pts(2).x; p.x; "["; pts(2).tag; "]"; LEN(pts(1).tag); ASC(pts(1).tag)
FOR i = 0 TO 2: FOR j = 0 TO 3: grid(i, j) = i * 10 + j: NEXT: NEXT
PRINT grid(2, 3); grid(1, 0)
REDIM grid(5, 5)
PRINT grid(2, 3); UBOUND(grid, 1); UBOUND(grid, 2)
DIM s AS STRING * 3
s = "x"
PRINT "["; s; "]"
a(3) = 5            ' implicit array 0..10
PRINT a(3); UBOUND(a)
SWAP p.x, pts(2).x
PRINT p.x; pts(2).x
' Nested records: assignment copies them too, also from array elements
TYPE Inner
    n AS INTEGER
    s AS STRING * 3
END TYPE
TYPE Outer
    id AS LONG
    in AS Inner
END TYPE
DIM o1 AS Outer, o2 AS Outer, os(1 TO 2) AS Outer
o1.id = 1: o1.in.n = 10: o1.in.s = "one"
o2 = o1
o2.in.n = 20
os(1) = o1
os(1).in.n = 30
os(2).in = o2.in
PRINT o1.in.n; o2.in.n; os(1).in.n; os(2).in.n; os(2).id
' SWAP of whole records and of nested records
o2.id = 2
SWAP o1, o2
PRINT o1.id; o1.in.n; o2.id; o2.in.n
SWAP o1.in, os(1).in
PRINT o1.in.n; os(1).in.n
' LSET and RSET on fixed-length fields
LSET o1.in.s = "ab"
PRINT "["; o1.in.s; "]";
RSET o1.in.s = "z"
PRINT "["; o1.in.s; "]";
RSET os(2).in.s = "long"
PRINT "["; os(2).in.s; "]"
' A record passed to a SUB: changes reach the caller, also for elements
' and nested records
DECLARE SUB Bump (x AS Inner)
Bump o1.in
Bump os(2).in
PRINT o1.in.n; os(2).in.n
ERASE os
PRINT os(1).in.n; os(2).id

SUB Bump (x AS Inner)
    DIM copy AS Inner
    copy = x
    copy.n = copy.n + 1
    x = copy
END SUB
