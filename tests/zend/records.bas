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
