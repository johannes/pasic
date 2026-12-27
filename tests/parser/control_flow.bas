IF A > 1 THEN
    PRINT "big"
ELSEIF A = 1 THEN
    PRINT "one"
ELSEIF A = 0 THEN
ELSE
    PRINT "small"
END IF
IF A THEN PRINT "yes" ELSE PRINT "no"
IF A THEN PRINT 1: PRINT 2 ELSE PRINT 3: PRINT 4
IF A THEN IF B THEN PRINT "ab" ELSE PRINT "a"
IF A THEN 100 ELSE 200
IF A GOTO Done
IF A THEN X = 1
SELECT CASE N%
    ' comments may precede the first CASE
    CASE 1
        PRINT "one"
    CASE 2, 3
        PRINT "two or three"
    CASE 4 TO 9, IS > 100
        PRINT "range"
    CASE < 0
        PRINT "negative"
    CASE ELSE
        PRINT "other"
END SELECT
SELECT CASE S$
    CASE "a" TO "m"
END SELECT
FOR I = 1 TO 10
    FOR J = 1 TO 10 STEP 2
        IF J = 5 THEN EXIT FOR
    NEXT J, I
FOR K = 10 TO 1 STEP -1: PRINT K: NEXT
WHILE X < 10
    X = X + 1
WEND
DO
    X = X - 1
LOOP UNTIL X = 0
DO WHILE X < 5
    IF X = 3 THEN EXIT DO
    X = X + 1
LOOP
DO UNTIL X = 0: X = X - 1: LOOP
DO
LOOP WHILE X
100 PRINT "hundred"
200 PRINT "two hundred"
Done:
END
