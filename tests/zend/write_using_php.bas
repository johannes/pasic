' WRITE and PRINT USING of @ values (docs/qbasic/input-output.md)
ON ERROR GOTO Trap
q$ = CHR$(34)
row@ = \JSON_DECODE@("{" + q$ + "name" + q$ + ":" + q$ + "Ann" + q$ + "," + q$ + "zip" + q$ + ":" + q$ + "007" + q$ + "," + q$ + "price" + q$ + ":" + q$ + "9.5" + q$ + "," + q$ + "n" + q$ + ":3," + q$ + "x" + q$ + ":0.25," + q$ + "ok" + q$ + ":true," + q$ + "no" + q$ + ":false," + q$ + "none" + q$ + ":null}", -1)

' WRITE: by the PHP type, so that INPUT # reads the same values back
WRITE ITEM@(row@, "name"), ITEM@(row@, "zip"), ITEM@(row@, "n"), ITEM@(row@, "x"), ITEM@(row@, "ok"), ITEM@(row@, "no"), ITEM@(row@, "none"), 1
WRITE NEW@("SplFileInfo", "a.txt")
f$ = \TEMPNAM$(\SYS_GET_TEMP_DIR$(), "pasic")
OPEN f$ FOR OUTPUT AS #1
WRITE #1, ITEM@(row@, "name"), ITEM@(row@, "zip"), ITEM@(row@, "n"), ITEM@(row@, "ok"), ITEM@(row@, "none")
CLOSE #1
OPEN f$ FOR INPUT AS #1
INPUT #1, a$, b$, c%, d%, e$
PRINT a$; "|"; b$; "|"; c%; "|"; d%; "|"; e$; "|"
CLOSE #1
KILL f$
WRITE row@
WRITE NEW@("ArrayObject")

' PRINT USING: the field decides, as in an assignment
PRINT USING "& costs ##.## (& items, zip \ \)"; ITEM@(row@, "name"); ITEM@(row@, "price"); ITEM@(row@, "n"); ITEM@(row@, "zip")
PRINT USING "#.## & & !"; ITEM@(row@, "x"); ITEM@(row@, "ok"); ITEM@(row@, "none"); ITEM@(row@, "name")
PRINT USING "###"; ITEM@(row@, "name")
PRINT USING "&"; row@
PRINT "end"
END

Trap:
PRINT "error"; ERR; ERR$
RESUME NEXT
