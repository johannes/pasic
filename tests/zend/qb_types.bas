OPTION TYPES QB
' QuickBASIC's INTEGER, LONG, and SINGLE
ON ERROR GOTO Trap
a% = 32767
PRINT "a% ="; a%
a% = a% + 1
PRINT "after overflow a% ="; a%
b& = a% * 2
PRINT "b& ="; b&
b& = 2147483647
b& = b& + 1
c& = 40000
a% = c&
PRINT "a% = c& gave"; a%
PRINT CINT(32767.4); CLNG(70000.6)
x = CINT(c&)
PRINT "1 / 3 ="; 1 / 3; 1# / 3
s! = 1 / 3
d# = 1 / 3
PRINT s!; d#; STR$(s!)
PRINT 16777217!, 123456789
f = 2 ^ 24 + 1
PRINT f
PRINT &HFFFF; &H8000; &HFFFF&; &H7FFFFFFF
PRINT -32768; 32768; 65536 * 2
PRINT 1E+20, 1.5D+20
d# = 1D+300
big! = d#
d# = 1 / 3
WRITE s!, d#, 2.5
END
Trap:
PRINT "error"; ERR
RESUME NEXT
