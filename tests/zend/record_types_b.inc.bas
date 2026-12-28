' The same TYPE as record_types_a.inc.bas: the same class
TYPE DateRec
    day AS INTEGER
    month AS INTEGER
    year AS LONG
END TYPE
DIM d AS DateRec
d.day = 24
PRINT "b:"; d.day
