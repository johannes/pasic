FOR I% = 1 TO 3
    IF I% = 1 THEN
        PRINT "one"
    ELSEIF I% = 2 THEN
        PRINT "two"
    ELSE
        PRINT "three"
    END IF
NEXT I%
FOR X = 1 TO 2 STEP .5: PRINT X;: NEXT: PRINT
FOR K% = 10 TO 1 STEP -3: PRINT K%;: NEXT: PRINT
S% = -1
FOR K% = 3 TO 1 STEP S%: PRINT K%;: NEXT: PRINT
FOR K% = 1 TO 0: PRINT "never": NEXT
PRINT "after empty loop"; K%
L% = 3
FOR K% = 1 TO L%
    L% = 10
    PRINT K%;
NEXT
PRINT
N% = 0
WHILE N% < 3
    N% = N% + 1
WEND
PRINT "while"; N%
DO
    N% = N% - 1
    IF N% = 1 THEN EXIT DO
LOOP
PRINT "do"; N%
DO WHILE N% < 5: N% = N% + 1: LOOP
DO UNTIL N% = 0: N% = N% - 1: LOOP
DO: N% = N% + 2: LOOP UNTIL N% >= 7
DO: N% = N% - 1: LOOP WHILE N% > 4
PRINT "loops"; N%
FOR I% = 1 TO 10
    FOR J% = 1 TO 10
        IF J% = 3 THEN EXIT FOR
    NEXT J%
    IF I% = 2 THEN EXIT FOR
NEXT I%
PRINT "exit"; I%; J%
IF 0 THEN PRINT "no" ELSE PRINT "single-line else"
IF 1 THEN PRINT "constant condition"
C% = 0
Again:
C% = C% + 1
IF C% < 3 GOTO Again
PRINT "goto"; C%
GOTO 100
PRINT "skipped"
100 PRINT "line number label"
END
PRINT "after END"
