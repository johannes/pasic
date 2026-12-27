' Operators and QuickBASIC type rules
PRINT 7 \ 2; -7 \ 2; 7 MOD 3; -7 MOD 3; 7.6 \ 2
PRINT 2 ^ 10; 2 ^ -1; -2 ^ 2; 2 ^ 3 ^ 2
PRINT 10 / 4; 10 / 5
PRINT 1 + 2 * 3 - 4
A% = 2.5: B% = 3.5: C% = -2.5
PRINT A%; B%; C%
D# = 7 / 2
PRINT D#
PRINT "con" + "cat" + "enate"
PRINT 1 < 2; 1 > 2; 1 = 1; "a" < "b"; "b" < "a"
PRINT NOT 0; NOT -1; NOT (1 = 1); 5 AND 3; 5 OR 3; 5 XOR 3
PRINT -1 EQV 0; 0 IMP 0; -1 IMP 0
PRINT (1 < 2) + 1
' Strings compare by bytes, not numerically as PHP's == would
PRINT "10" = "1E1"; "abc" = "abc"; "B" > "A"
CONST PI# = 3.14159, N% = 3, GREETING$ = "hi"
PRINT PI#; N%; GREETING$; -N%
