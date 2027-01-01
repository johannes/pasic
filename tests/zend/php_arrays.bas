' PHP arrays (designs/PHPARRAYS.md): ITEM, HASITEM%, APPEND, REMOVE, ARRAY@,
' MAP@, TOARRAY@, FROMARRAY
LOAD "php_arrays_lib.inc.php"
TYPE Point
    x AS INTEGER
    y AS INTEGER
END TYPE
ON ERROR GOTO Trap

' ---- reading: flat and nested keys, missing levels give null
q$ = CHR$(34)
row@ = \JSON_DECODE@("{" + q$ + "city" + q$ + ":" + q$ + "Berlin" + q$ + "," + q$ + "n" + q$ + ":" + q$ + "42" + q$ + "," + q$ + "tags" + q$ + ":[" + q$ + "a" + q$ + "," + q$ + "b" + q$ + "]," + q$ + "none" + q$ + ":null}", -1)
PRINT ITEM$(row@, "city"); ITEM%(row@, "n"); ITEM#(row@, "n") / 8; " "; ITEM$(row@, "tags", 1)
PRINT "["; ITEM$(row@, "nope"); "]["; ITEM$(row@, "nope", "deeper", 3); "]"; ITEM%(row@, "tags", 7); ITEM%(row@, "none")
PRINT \COUNT%(ITEM@(row@, "tags")); \IS_NULL%(ITEM@(row@, "none")); \IS_NULL%(ITEM@(row@, "city"))
k$ = "city": i% = 0
PRINT ITEM$(row@, k$); ITEM$(row@, "tags", i%); ITEM$(row@, "tags", i% + 1)
PRINT ITEM$(\PARSE_URL@("https://example.org:8080/x"), "host"); ITEM%(\PARSE_URL@("https://example.org:8080/x"), "port")
' Numeric string keys are integer keys, as in PHP; @ keys work too
list@ = ARRAY@("zero", "one", "two")
PRINT ITEM$(list@, "1"); ITEM$(list@, 2 = 2); ITEM$(list@, i% - 1 + 3)
FOREACH key@, v@ IN row@
    IF \IS_STRING%(v@) THEN PRINT ITEM$(row@, key@); " ";
NEXT
PRINT
' Not containers: a number or null gives null; a string is error 13
n@ = 5
PRINT "["; ITEM$(n@, 1); "]["; ITEM$(nothing@, "x"); "]"
s@ = "abc"
PRINT ITEM$(s@, 1)
PRINT ITEM$(\STRTOUPPER@("abc"), 0)
' Conversions: a non-numeric string to a number is error 13
PRINT ITEM%(row@, "city")
PRINT ITEM%(row@, "tags")

' ---- HASITEM%: isset(), so null values count as missing
PRINT HASITEM%(row@, "city"); HASITEM%(row@, "none"); HASITEM%(row@, "nope"); HASITEM%(row@, "tags", 1); HASITEM%(row@, "tags", 2); HASITEM%(row@, "nope", 1)
IF HASITEM%(row@, "city") AND NOT HASITEM%(row@, "zip") THEN PRINT "city, no zip"
PRINT HASITEM%(s@, 1); HASITEM%(n@, 1)

' ---- writing: nested levels are created; APPEND; copy-on-write
ITEM(cfg@, "db", "host") = "localhost"
ITEM(cfg@, "db", "port") = 5432
ITEM%(cfg@, "db", "retries") = 2.6
ITEM(cfg@, "debug") = 1 = 1
APPEND cfg@, "hosts", "a"
APPEND cfg@, "hosts", "b"
copy@ = cfg@
ITEM(copy@, "db", "host") = "changed"
APPEND copy@, "hosts", "c"
PRINT \JSON_ENCODE$(cfg@)
PRINT \JSON_ENCODE$(copy@)
DIM fixed AS STRING * 4
fixed = "ab"
APPEND l@, fixed
APPEND l@, 2.5
APPEND l@, ARRAY@(1, 2)
DIM pt AS Point
pt.x = 3: pt.y = 4
APPEND l@, pt
pt.x = 30
PRINT \JSON_ENCODE$(l@); " "; ITEM%(l@, 3, "X")
' Containers in array elements and record fields
DIM rows@(1 TO 2)
ITEM(rows@(2), "name") = "second"
APPEND rows@(2), "tags", "t"
PRINT \JSON_ENCODE$(rows@(2)); \IS_NULL%(rows@(1))
' Writing into a scalar is error 13
num@ = 5
ITEM(num@, "x") = 1
str@ = "abc"
ITEM(str@, 0) = "X"
APPEND str@, "d"
t$ = str@
PRINT t$

' ---- REMOVE: unset(); a missing key is nothing
REMOVE cfg@, "debug"
REMOVE cfg@, "db", "port"
REMOVE cfg@, "nope"
REMOVE cfg@, "nope", "deeper"
REMOVE cfg@, "hosts", 0
PRINT \JSON_ENCODE$(cfg@)
REMOVE str@, 0

' ---- ArrayAccess objects and PasicArray
b@ = NEW@("Bag")
ITEM(b@, "k") = "v"
APPEND b@, "w"
PRINT ITEM$(b@, "k"); HASITEM%(b@, "k"); HASITEM%(b@, "z")
REMOVE b@, "k"
PRINT HASITEM%(b@, "k")
DIM prices#(1 TO 3)
prices#(2) = 9.5
pa@ = \same@(prices#())
PRINT ITEM#(pa@, 2); HASITEM%(pa@, 3); HASITEM%(pa@, 4)
ITEM(pa@, 3) = 1.25
PRINT prices#(3)

' ---- ARRAY@ and MAP@: constants and expressions
PRINT \JSON_ENCODE$(ARRAY@()); \JSON_ENCODE$(ARRAY@(1, "two", 3.5)); \JSON_ENCODE$(MAP@("a", 1, "b", ARRAY@(), 7, "seven"))
x% = 5: name$ = "n"
PRINT \JSON_ENCODE$(MAP@(name$, x%, name$ + "2", x% * 2, "list", ARRAY@(x%, x% + 1))); \JSON_ENCODE$(MAP@("5", "five", "a", 1))
PRINT \JSON_ENCODE$(ARRAY@(row@ , ITEM$(row@, "city"))) = \JSON_ENCODE$(ARRAY@(row@, "Berlin"))

' ---- TOARRAY@: a copy with the subscripts as keys
DIM grid%(1 TO 2, 0 TO 1)
grid%(1, 1) = 11: grid%(2, 0) = 20
PRINT \JSON_ENCODE$(TOARRAY@(grid%())); \JSON_ENCODE$(TOARRAY@(prices#()))
DIM pts(1 TO 2) AS Point
pts(2).x = 5
copied@ = TOARRAY@(pts())
pts(2).x = 50
PRINT \JSON_ENCODE$(copied@)

' ---- FROMARRAY: a dynamic array takes the source's bounds
FROMARRAY names$(), \EXPLODE@(",", "a,b,c")
PRINT LBOUND(names$); UBOUND(names$); names$(0); names$(2)
FROMARRAY nums%(), MAP@(3, "30", 5, 50)
PRINT LBOUND(nums%); UBOUND(nums%); nums%(3); nums%(4); nums%(5)
REDIM dyn$(1 TO 2)
FROMARRAY dyn$(), ARRAY@("x")
PRINT LBOUND(dyn$); UBOUND(dyn$); dyn$(0)
FROMARRAY again#(), pa@
PRINT LBOUND(again#); UBOUND(again#); again#(2) + again#(3)
' A static array keeps its bounds
DIM st%(1 TO 3)
st%(1) = 1
FROMARRAY st%(), MAP@(2, 2, 3, 3)
PRINT st%(1); st%(2); st%(3)
FROMARRAY st%(), ARRAY@(0)
PRINT "after"
FROMARRAY st%(), MAP@("a", 1)
FROMARRAY st%(), ARRAY@("x", "y")
DIM fx(1 TO 2) AS STRING * 3
FROMARRAY fx(), MAP@(1, "abcdef", 2, "z")
PRINT "["; fx(1); "]["; fx(2); "]"
DIM recs(0 TO 1) AS Point
pt.x = 7: pt.y = 8
FROMARRAY recs(), ARRAY@(pt)
PRINT recs(0).x; recs(0).y; recs(1).x
FROMARRAY recs(), ARRAY@(5)
FROMARRAY e%(), ARRAY@()
PRINT UBOUND(e%)
FROMARRAY e%(), n@
END

Trap:
PRINT "error"; ERR; ERR$
RESUME NEXT
