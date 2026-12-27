' DATA/READ/RESTORE, PRINT USING, string functions, SELECT CASE ranges
DATA 1, 2.5, "three, quoted", &H10
DATA unquoted text
Second:
DATA 42
READ a, b, c$, d, e$
PRINT a; b; c$; d; e$
RESTORE Second
READ f
PRINT f
PRINT USING "##.##"; 3.14159
PRINT USING "###,###.##"; 1234567.891
PRINT USING "$$###.##"; 12.5
PRINT USING "+$$###.##"; -12.5
PRINT USING "**#.#"; 2.25
PRINT USING "#.##"; 123.456
PRINT USING "! \  \ &"; "Hello"; "World"; "rest"
PRINT USING "Item ## costs $$#.##_!"; 3; 4.5
PRINT USING "##"; 1; 2; 3
PRINT MID$("abcdef", 2, 3); LEFT$("abc", 2); RIGHT$("abc", 2); INSTR("hello", "l"); UCASE$("mixed")
PRINT STRING$(3, "*"); STRING$(2, 65); SPACE$(2); "|"; STR$(-5); STR$(5); VAL(" 1 2.5e1 ")
PRINT HEX$(255); " "; OCT$(8); CVI(MKI$(-2)); CVD(MKD$(1.25)); LEN(MKS$(1))
PRINT "tab"; TAB(10); "x"; SPC(3); "y"
FOR k = 1 TO 4
    SELECT CASE CHR$(64 + k)
        CASE "A": PRINT "first";
        CASE "B" TO "C": PRINT " range";
        CASE IS > "C": PRINT " big"
    END SELECT
NEXT
WRITE 1, "two", 3.5
