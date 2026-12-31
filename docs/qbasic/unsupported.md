# Not supported

PASIC programs run inside PHP, also on web servers, where there is no screen, no PC hardware, and no DOS. (Graphics are drawn into PHP images: see [Graphics](graphics.md).) Features that only make sense there are left out. Most of them give a compile error that says why, for example:

```
SHELL is not supported in PASIC (DOS process model; use LOAD or PHP functions)
```

## Left out on purpose

| Feature | Reason | Instead |
|---|---|---|
| `SCREEN` 3, 4, and 10 | Hercules, Olivetti, and monochrome EGA modes | The other [graphics](graphics.md) modes |
| `KEY`, `ON KEY`, `ON TIMER`, `ON PLAY`, `ON PEN`, `ON STRIG`, `ON COM` | Hardware event trapping | Poll `INKEY$` or `TIMER` in a loop |
| `BLOAD`, `BSAVE`, `INP`, `OUT`, `WAIT`, `CALL INTERRUPT`, `SADD` | Memory and hardware access | Files; the [console's](console.md) small `PEEK`/`POKE` emulation |
| `SHELL`, `CHAIN`, `COMMON`, `RUN` | The DOS process model | [`LOAD`](../extensions/load.md) to combine files; PHP's `\EXEC`, `\PROC_OPEN@`, … to run programs |
| `DEF FN` | Legacy | `FUNCTION` |
| `LPOS` | Printer position | — |
| `SETMEM` | Memory management in the DOS runtime | — |
| `DATE$ =`, `TIME$ =` | Setting the system clock | — |
| `IOCTL`, `IOCTL$`, `OPEN COM` | DOS devices | — |
| `BYVAL`, `SEG`, `CDECL`, `ALIAS` | Calls into other languages | [PHP functions](../extensions/php-functions.md) |
| `$INCLUDE`, `$DYNAMIC`, `$STATIC` metacommands | Ignored (they are comments) | [`LOAD`](../extensions/load.md) |

## Not yet supported

These may come in a later version:

- `ON ERROR RESUME NEXT` and `ON LOCAL ERROR GOTO` (QuickBASIC 7 / Visual Basic for DOS)
- Arithmetic in `CONST` values (`CONST SIZE = 2 * 40`); see [Variables](variables.md#const)
- `RETURN label`
- `PLAY` with `X` and `VARPTR$`

## Pitfall: unknown names with parentheses

As in QuickBASIC, a name followed by parentheses that is not a known function or `SUB` is taken to be an element of an implicit array. So `x = SETMEM(0)` or `IF INP(&H60) = 1 THEN …` compiles, but reads an array element that is always 0. A statement that PASIC does not know, such as `IOCTL #1, "x"`, gives "SUB IOCTL is not defined".

## Words that are still names

`NAME`, `FILES`, `RESET`, `CLEAR`, `LOCK`, `UNLOCK`, `MKDIR`, `CHDIR`, `RMDIR`, `ENVIRON`, `TRON`, and `TROFF` are statements, but PASIC also accepts them as variable names, unlike QuickBASIC: a line that assigns to them, such as `name = 1` or `files(2) = 3`, is an assignment. They cannot be labels.
