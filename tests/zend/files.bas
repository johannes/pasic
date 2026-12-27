' Sequential and random-access files (via PHP streams)
OPEN "php://memory" FOR OUTPUT AS #3
CLOSE #3
f$ = "pasic-files-test.tmp"
OPEN f$ FOR OUTPUT AS #1
PRINT #1, "line one"
WRITE #1, "a,b", 2
PRINT #1, 3; 4
CLOSE #1
OPEN f$ FOR APPEND AS #1
PRINT #1, "appended"
CLOSE
OPEN f$ FOR INPUT AS #2
LINE INPUT #2, l$
INPUT #2, s$, n
INPUT #2, p, q
PRINT l$; "|"; s$; "|"; n; p; q; LOF(2) > 0
LINE INPUT #2, l$
PRINT l$; EOF(2)
CLOSE #2
OPEN f$ FOR RANDOM AS #1 LEN = 12
FIELD #1, 4 AS a$, 8 AS d$
FIELD #1, 12 AS whole$
LSET a$ = "ab"
LSET d$ = MKD$(2.5)
PUT #1, 2
LSET a$ = "zz"
GET #1, 2
PRINT "["; a$; "]"; CVD(d$); LEN(whole$); LOF(1)
RSET a$ = "r"
PRINT "["; a$; "]"
CLOSE
KILL f$
ON ERROR GOTO Missing
OPEN f$ FOR INPUT AS #1
PRINT "end"
END
Missing:
PRINT "error"; ERR
RESUME NEXT
