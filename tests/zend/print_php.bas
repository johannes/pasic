' PRINT of @ values: converted as PHP's echo converts them
ON ERROR GOTO Trap
i@ = 42: d@ = 2.5: w@ = 2#: s@ = "text"
PRINT "["; i@; "]["; d@; "]["; w@; "]["; s@; "]["; nothing@; "]"
PRINT "["; \BOOLVAL@(-1); "]["; \BOOLVAL@(0); "]["; \INTDIV@(7, 2); "]["; 0.1 + 0.2; "]"
PRINT 1; i@; 2, s@, \STRTOUPPER@("x")
PRINT \JSON_DECODE@("1e100"); " "; \JSON_DECODE@("-0.0")
PRINT NEW@("SplFileInfo", "/tmp/file.txt")
row@ = ARRAY@(1, 2)
PRINT ITEM@(row@, 1); ITEM@(row@, 9); "|"
PRINT row@
PRINT NEW@("ArrayObject")
PRINT "end"
END

Trap:
PRINT "error"; ERR; ERR$
RESUME NEXT
