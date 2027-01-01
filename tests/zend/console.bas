' Console capability (PHP CLI only): screen, colors, viewport, DOS memory.
' Without a terminal the screen is printed as a snapshot at the end.
SCREEN 0: WIDTH 80, 25
COLOR 14, 1
CLS
LOCATE 1, 1: PRINT "Title line";
LOCATE 25, 60: PRINT "status line";
VIEW PRINT 3 TO 6
FOR i = 1 TO 6: PRINT "scroll"; i: NEXT
VIEW PRINT
LOCATE 10, 5: PRINT "row"; CSRLIN; "col"; POS(0)
LOCATE 12, 78: PRINT "wrap";
DEF SEG = 0: PRINT PEEK(1047); : POKE 1047, 3: PRINT PEEK(1047): DEF SEG
' BIOS scroll via CALL ABSOLUTE: MOV AX,0601 MOV CX,0E00 MOV DX,0F4F MOV BH,07 INT 10 RETF
DIM code%(1 TO 8)
DEF SEG = VARSEG(code%(1))
p = VARPTR(code%(1))
FOR i = 0 TO 13: READ b: POKE p + i, b: NEXT
LOCATE 15, 1: PRINT "first";
LOCATE 16, 1: PRINT "second";
CALL ABSOLUTE(VARPTR(code%(1)))
DEF SEG
LOCATE 20, 1: PRINT CHR$(201); STRING$(3, 205); CHR$(187)
COLOR 14, 1: LOCATE 21, 1: PRINT "Q";: COLOR 7, 0
LOCATE 22, 1: PRINT SCREEN(20, 1); SCREEN(21, 1); SCREEN(21, 1, 1)
DATA &HB8,&H01,&H06,&HB9,&H00,&H0E,&HBA,&H4F,&H0F,&HB7,&H07,&HCD,&H10,&HCB
