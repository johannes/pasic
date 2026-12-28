' Integer division `\` truncates toward zero; the operands are rounded to
' integers first. Zero divides raise error 11, MIN \ -1 error 6. Constant
' and variable divisors take different code paths on Zend.
a% = 7: b% = -7
PRINT a% \ 2; b% \ 2; a% \ -2; b% \ -2; 6 \ 3; 0 \ 5
d% = 2: e% = -2
PRINT a% \ d%; b% \ d%; a% \ e%; b% \ e%; 6 \ d%; 0 \ d%
PRINT a% \ 1; a% \ -1; b% \ -1; 7.6 \ 2; 7.4 \ 2.5; 2.5 \ 1; 3.5 \ 1
' Expression operands (temporaries) on both sides
PRINT (a% + 1) \ (d% + 1); (a% * 10) \ 7; 100 \ (e% - 1)
big& = 9223372036854775807
min& = -big& - 1
PRINT big& \ 2; min& \ 2; min& \ big&; big& \ min&; min& \ 1
m1% = -1
PRINT big& \ m1%
FOR i% = -3 TO 3
    PRINT 10 \ (i% * 2 + 1);
NEXT
PRINT

ON ERROR GOTO Trap
z% = 0
PRINT a% \ z%
PRINT a% \ 0
PRINT (a% + 1) \ (z% * 3)
PRINT min& \ m1%
PRINT min& \ -1
PRINT -min&
PRINT "done"
END

Trap:
PRINT "error"; ERR; ERR$
RESUME NEXT
