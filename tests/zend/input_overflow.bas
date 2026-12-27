' INPUT re-asks ("Redo from start") on a wrong field count or a bad
' number; integer + - * overflow raises error 6.
INPUT "Name, age"; n$, age%
PRINT n$; age%
INPUT x
PRINT x

ON ERROR GOTO Trap
big& = 9223372036854775807
PRINT big& - 1
y& = big& + 1
PRINT "resumed"; y&
y& = -big& - 2
y& = big& * 2
y& = 3037000500 * 3037000500
z# = big& + 1#
PRINT z# > 0
END

Trap:
PRINT "error"; ERR; "at"; ERL
RESUME NEXT
