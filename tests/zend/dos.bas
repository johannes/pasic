' DOS file system statements, locks, MBF numbers, ENVIRON, TRON, CLEAR
ON ERROR GOTO Failed
d$ = "pasic-dos.tmp"
MKDIR d$
OPEN d$ + "/one.txt" FOR OUTPUT AS #1
WIDTH #1, 5
PRINT #1, "abcdefghij"
PRINT "FILEATTR:"; FILEATTR(1, 1); FILEATTR(1, 2) > 0
CLOSE #1
OPEN d$ + "/one.txt" FOR INPUT AS #1
LINE INPUT #1, a$: LINE INPUT #1, b$
PRINT a$; "|"; b$; FILEATTR(1, 1)
RESET
MKDIR d$ + "/sub"
NAME d$ + "/one.txt" AS d$ + "/two.dat"
FILES d$ + "/"
FILES d$ + "/*.DAT"
FILES d$ + "/*.none"
NAME d$ + "/missing" AS d$ + "/x"
NAME d$ + "/two.dat" AS d$ + "/sub"
MKDIR d$
CHDIR d$ + "/nowhere"
RMDIR d$
CHDIR d$
OPEN "two.dat" FOR BINARY AS #1
PRINT "BINARY, RANDOM:"; FILEATTR(1, 1);
OPEN "two.dat" FOR RANDOM AS #2
PRINT FILEATTR(2, 1);
OPEN "two.dat" FOR APPEND AS #3
PRINT FILEATTR(3, 1)
CLOSE
CHDIR ".."

' Locks
f$ = d$ + "/two.dat"
OPEN f$ FOR BINARY LOCK READ WRITE AS #1
OPEN f$ FOR BINARY SHARED AS #2
OPEN f$ FOR BINARY LOCK WRITE AS #3
LOCK #2
UNLOCK #1
LOCK #2, 1 TO 4
PRINT "locked by #2"
OPEN f$ FOR RANDOM ACCESS READ LOCK READ AS #3
UNLOCK #2
OPEN f$ FOR RANDOM ACCESS READ LOCK READ AS #3
PRINT "#3 got the lock"
CLOSE
OPEN d$ + "/missing" FOR BINARY ACCESS READ AS #1
OPEN f$ FOR INPUT ACCESS WRITE AS #1
OPEN f$ FOR BINARY ACCESS WRITE AS #1
xy$ = "XY": PUT #1, 1, xy$
CLOSE #1
OPEN f$ FOR INPUT AS #1: LINE INPUT #1, a$: CLOSE #1
PRINT a$

KILL f$
RMDIR d$ + "/sub"
RMDIR d$

' Microsoft Binary Format
FOR i = 1 TO 4
    READ v#
    s$ = MKSMBF$(v#): dd$ = MKDMBF$(v#)
    PRINT v#; Bytes$(s$); " "; Bytes$(dd$); CVSMBF(s$); CVDMBF(dd$)
NEXT
DATA 1, -2.5, 10, 0.1
PRINT CVSMBF(MKSMBF$(1E+38)); CVDMBF(MKDMBF$(1D+38))
PRINT CVSMBF(MKSMBF$(1E+38 * 10))

' ENVIRON, FRE, SLEEP
ENVIRON "PASIC_DOS_TEST=hello"
PRINT ENVIRON$("PASIC_DOS_TEST")
ENVIRON "PASIC_DOS_TEST="
PRINT LEN(ENVIRON$("PASIC_DOS_TEST")); FRE("") > 0; FRE(-1) > 0
ENVIRON "novalue"
SLEEP 0.01

' TRON / TROFF
TRON
x = 1: PRINT x
TROFF
PRINT

' CLEAR
TYPE Pair
    a AS INTEGER
    b AS STRING * 3
END TYPE
DIM r AS Pair, arr(2), dyn(1 TO 2) AS STRING, fixed AS STRING * 2
REDIM dyn(1 TO 3) AS STRING
r.a = 7: r.b = "abc": arr(1) = 5: dyn(3) = "x": fixed = "zz": t$ = "text": n = 3
pass = 0
Again:
PRINT r.a; LEN(r.b); arr(1); LEN(t$); n; later; LEN(fixed)
later = 9
IF pass = 0 THEN
    OPEN "dos.bas" FOR INPUT AS #4
    CLEAR
    PRINT "open after CLEAR:"; FREEFILE
    pass = 1: GOTO Again
END IF
PRINT UBOUND(arr)
PRINT UBOUND(dyn)
END

Failed:
PRINT "error"; ERR
RESUME NEXT

FUNCTION Bytes$ (s$)
    FOR k = 1 TO LEN(s$)
        h$ = h$ + RIGHT$("0" + HEX$(ASC(MID$(s$, k, 1))), 2)
    NEXT
    Bytes$ = h$
END FUNCTION
