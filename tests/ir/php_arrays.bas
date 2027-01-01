' PHP arrays (designs/PHPARRAYS.md) in the IR
a@ = MAP@("k", 1, "list", ARRAY@())
k$ = "k"
PRINT ITEM%(a@, k$); HASITEM%(a@, "list", 0)
ITEM(a@, "x", 2) = "two"
APPEND a@, "list", k$ + "!"
REMOVE a@, "x"
DIM rows@(2)
ITEM(rows@(1), "n") = 1
l@ = ARRAY@(k$, 2)
DIM d#(1 TO 3)
PRINT \COUNT%(TOARRAY@(d#()))
FROMARRAY d#(), l@
FROMARRAY e$(), l@
' An array named ITEM keeps its meaning
DIM item$(3)
item$(1) = "x"
PRINT item$(1)
