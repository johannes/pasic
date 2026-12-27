' SWAP of variables, parameters, array elements, record fields, records
DECLARE SUB Swap2 (a%, b%)
TYPE Pt
    x AS INTEGER
    y AS INTEGER
END TYPE
x% = 3: y% = 4
SWAP x%, y%
PRINT x%; y%
a$ = "left": b$ = "right"
SWAP a$, b$
PRINT a$; " "; b$
Swap2 x%, y%
PRINT x%; y%
DIM v#(2)
v#(1) = 1.5: v#(2) = 2.5
SWAP v#(1), v#(2)
PRINT v#(1); v#(2)
DIM p AS Pt, q AS Pt
p.x = 1: p.y = 2: q.x = 3: q.y = 4
SWAP p, q
PRINT p.x; p.y; q.x; q.y
SWAP p.x, q.y
PRINT p.x; q.y

SUB Swap2 (a%, b%)
    SWAP a%, b%
END SUB
