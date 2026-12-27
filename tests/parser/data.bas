DATA "Alice", 25, "Bob", 31
DATA 1.5, &H10, unquoted text , "with, comma", ""
DATA 1,,3
DATA "quoted: colon": PRINT "after data"
Names:
DATA "Carol", 40
READ NAME$, AGE%
READ A(1), B$
RESTORE
RESTORE Names
RESTORE 100
