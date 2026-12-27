' MID$ statement, REDIM PRESERVE, ERASE, BINARY files, GET/PUT with
' variables and records, SEEK, LOC, INPUT$, LEN of variables.
TYPE Rec
    id AS INTEGER
    big AS LONG
    ratio AS SINGLE
    total AS DOUBLE
    tag AS STRING * 4
END TYPE

a$ = "Hello World"
MID$(a$, 7) = "PASIC!!!"
PRINT a$
MID$(a$, 1, 2) = "xyz"
PRINT a$

DIM r AS Rec
PRINT LEN(r); LEN(r.tag); LEN(i%); LEN(l&); LEN(s!); LEN(d#); LEN(untyped)

REDIM v(1 TO 3)
FOR i = 1 TO 3: v(i) = i * 10: NEXT
REDIM PRESERVE v(1 TO 5)
PRINT v(1); v(3); v(5); UBOUND(v)
REDIM PRESERVE v(2 TO 3)
PRINT v(2); v(3); LBOUND(v)

DIM fixed(3)
fixed(2) = 7
ERASE fixed
PRINT fixed(2); UBOUND(fixed)
ERASE v
ON ERROR GOTO Trap
PRINT v(2)
REDIM v(4)
PRINT UBOUND(v)

f$ = "gaps.tmp"
OPEN f$ FOR BINARY AS #1
n% = -2: big& = 100000: s! = 1.5: d# = 2.25: t$ = "ab"
PUT #1, , n%
PUT #1, , big&
PUT #1, , s!
PUT #1, , d#
PUT #1, 30, t$
PRINT LOF(1); LOC(1); SEEK(1)
SEEK #1, 1
GET #1, , n2%
GET #1, , big2&
GET #1, , s2!
GET #1, , d2#
PRINT n2%; big2&; s2!; d2#
t2$ = SPACE$(2)
GET #1, 30, t2$
PRINT t2$; SEEK(1)
SEEK #1, 3
PRINT ASC(INPUT$(1, #1)); EOF(1)
CLOSE #1
KILL f$

OPEN f$ FOR RANDOM AS #1 LEN = LEN(r)
FOR i = 1 TO 3
    r.id = i: r.big = i * 70000: r.ratio = i / 4: r.total = i * 1.5: r.tag = "r" + STR$(i)
    PUT #1, i, r
NEXT
DIM back AS Rec
GET #1, 2, back
PRINT back.id; back.big; back.ratio; back.total; "["; back.tag; "]"
GET #1, , back
PRINT back.id; LOC(1); LOF(1)
CLOSE #1
KILL f$

OPEN f$ FOR OUTPUT AS #1: PRINT #1, "abcdef": CLOSE #1
OPEN f$ FOR INPUT AS #1
PRINT INPUT$(3, #1); "|"; INPUT$(2, #1)
CLOSE #1
KILL f$
END

Trap:
PRINT "error"; ERR
RESUME NEXT
