# Not supported

PASIC programs run inside PHP, also on web servers, where there is no screen, no PC hardware, and no DOS. (Graphics are drawn into PHP images: see [Graphics](graphics.md).) Features that only make sense there are left out. Most of them give a compile error that says why, for example:

```
SHELL is not supported in PASIC (DOS process model; use LOAD or PHP functions)
```

## Left out on purpose

| Feature | Reason | Instead |
|---|---|---|
| `SCREEN` 3, 4, and 10 | Hercules, Olivetti, and monochrome EGA modes | The other [graphics](graphics.md) modes |
| `KEY`, `ON KEY`, `ON TIMER`, `ON PLAY`, `ON PEN`, `ON STRIG`, `ON COM`, `ON UEVENT`, `TIMER ON`/`OFF`/`STOP` and the like, `UEVENT` | Hardware event trapping | Poll `INKEY$` or `TIMER` in a loop |
| `STICK`, `STRIG`, `PEN` | Joystick and light pen | — |
| `BLOAD`, `BSAVE`, `INP`, `OUT`, `WAIT`, `CALL INTERRUPT`, `CALL INTERRUPTX`, `SADD` | Memory and hardware access | Files; the [console's](console.md) small `PEEK`/`POKE` emulation |
| `SHELL`, `CHAIN`, `COMMON`, `RUN` | The DOS process model | [`LOAD`](../extensions/load.md) to combine files; PHP's `\EXEC`, `\PROC_OPEN@`, … to run programs |
| `LPOS` | Printer position | — |
| `SETMEM` | Memory management in the DOS runtime | — |
| `DATE$ =`, `TIME$ =` | Setting the system clock | — |
| `IOCTL`, `IOCTL$`, `ERDEV`, `ERDEV$`, `OPEN COM` | DOS devices | — |
| `BYVAL`, `SEG`, `CDECL`, `ALIAS`, `CALLS` | Calls into other languages | [PHP functions](../extensions/php-functions.md) |
| `$INCLUDE`, `$DYNAMIC`, `$STATIC` metacommands | Ignored (they are comments) | [`LOAD`](../extensions/load.md) |

## Unknown names with parentheses

As in QuickBASIC, a name followed by parentheses that is not a known function or `SUB` is taken to be an element of an implicit array. The QuickBASIC functions in the table above are the exception: `x = SETMEM(0)` or `IF INP(&H60) = 1 THEN …` is a compile error that names the reason, unless the program declared an array of that name with `DIM`. Other names, for example a misspelt function, still make an implicit array, whose elements are 0.

## Words that are still names

`NAME`, `FILES`, `RESET`, `CLEAR`, `LOCK`, `UNLOCK`, `MKDIR`, `CHDIR`, `RMDIR`, `ENVIRON`, `TRON`, `TROFF`, `TIMER`, `PEN`, `STRIG`, `COM`, and `UEVENT` are statements, but PASIC also accepts them as variable names, unlike QuickBASIC: a line that assigns to them, such as `name = 1` or `files(2) = 3`, is an assignment. They cannot be labels.
