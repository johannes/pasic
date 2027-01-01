' PHP arrays (designs/PHPARRAYS.md): compile errors
x# = 1.5
a@ = ARRAY@(1)
PRINT ITEM(a@, 1)
PRINT ITEM$(a@)
PRINT ITEM$(a@, x#)
s$ = "abc"
PRINT ITEM$(s$, 1)
PRINT ITEM$(x#, 1)
PRINT HASITEM(a@, 1)
m@ = MAP@("a")
m@ = ARRAY$(1)
ITEM(s$, 1) = 2
ITEM(\STRTOUPPER@("x"), 1) = 2
DIM nums(3)
APPEND a@, nums()
APPEND a@
REMOVE a@
REMOVE a@, , 1
FROMARRAY nums, a@
DIM g(2, 2)
FROMARRAY g(), a@
FROMARRAY nums(), 5
PRINT TOARRAY@(nums)
PRINT TOARRAY@(nope())
m@ = MAP@(x#, 1)
