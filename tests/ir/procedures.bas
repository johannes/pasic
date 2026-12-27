DECLARE FUNCTION Twice% (n%)
DIM SHARED total
ON ERROR GOTO Handler
total = Twice%(3) + 1
GOSUB Show
END
Show:
    PRINT total
    RETURN
Handler:
    RESUME NEXT
FUNCTION Twice% (n%)
    Twice% = n% * 2
END FUNCTION
