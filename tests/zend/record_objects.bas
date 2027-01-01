' Records are objects of their TYPE's PHP class (designs/RECORDCLASSES.md):
' passed to PHP as themselves, copied into and out of @ variables.
LOAD "record_objects_lib.inc.php"
TYPE Pt
    x AS INTEGER
    y AS DOUBLE
    tag AS STRING * 4
END TYPE
TYPE Other
    x AS INTEGER
END TYPE
DIM p AS Pt, q AS Pt, pts(1 TO 2) AS Pt, o AS Other
p.x = 1: p.y = 2.5: p.tag = "ab"
PRINT \GET_CLASS$(p); " "; \JSON_ENCODE$(p)
' PHP sees the variable itself: a PHP function that changes a field
' changes p.
\pasic_test_bump(p)
PRINT p.x
' Into an @ variable: a copy
c@ = p
p.x = 100
PRINT \JSON_ENCODE$(c@); p.x
' From an @ variable: the fields are copied
q = c@
PRINT q.x; q.y; "["; q.tag; "]"
q = NEW@("pasic\Pt")
PRINT q.x; "["; q.tag; "]"; LEN(q.tag)
' @ arrays hold copies too
DIM bag@(2)
bag@(1) = p
p.x = 5
PRINT \JSON_ENCODE$(bag@(1))
' A record array to PHP: a PasicArray of the element objects
pts(2).x = 7
PRINT \pasic_test_second_x%(pts())
PRINT pts(2).x; pts(1).x; "["; pts(1).tag; "]"
' Wrong values for a record: error 13
ON ERROR GOTO Failed
q = o@
q = NEW@("pasic\Other")
q = NEW@("ArrayObject")
PRINT "done"
END

Failed:
    PRINT "Error"; ERR; ERR$
    RESUME NEXT
