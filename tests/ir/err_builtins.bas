' QuickBASIC built-ins that PASIC leaves out are errors, not implicit arrays
x = INP(&H60)
y = STICK(0) + STRIG(1) + PEN(3)
e = ERDEV: e$ = ERDEV$
s$ = IOCTL$(1)
m = SETMEM(0) + SADD(a$)
DATE$ = "01-01-2000"
TIME$ = "12:00:00"
CALL INTERRUPT(&H21, r, r)
' Still fine: declared arrays and variables with these names
DIM inp(3), stick(2)
inp(1) = 2: z = inp(1) + stick(0)
pen = 3: com = pen + 1: timer2 = TIMER: PRINT SCREEN(1, 1)
Handler:
