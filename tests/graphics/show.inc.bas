' Prints the pixels of a rectangle, one character per pixel: the attribute
' as a hex digit, '.' for 0, '-' outside the viewport.
SUB Show (x1, y1, x2, y2)
    FOR y = y1 TO y2
        row$ = ""
        FOR x = x1 TO x2
            c = POINT(x, y)
            IF c < 0 THEN
                row$ = row$ + "-"
            ELSEIF c = 0 THEN
                row$ = row$ + "."
            ELSE
                row$ = row$ + HEX$(c MOD 16)
            END IF
        NEXT
        PRINT row$
    NEXT
END SUB
