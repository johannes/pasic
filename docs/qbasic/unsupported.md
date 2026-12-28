# Not supported

PASIC programs run inside PHP, also on web servers, where there is no screen, no PC hardware, and no DOS. Features that only make sense there are left out. Most of them give a compile error that says why, for example:

```
SLEEP is not supported in PASIC (would block a web worker; call \USLEEP explicitly)
```

## Left out on purpose

| Feature | Reason | Instead |
|---|---|---|
| `SCREEN` modes other than 0, `PSET`, `PRESET`, `LINE` (graphics), `CIRCLE`, `DRAW`, `PAINT`, `PALETTE`, `VIEW` (graphics), `WINDOW`, `PCOPY`, graphics `GET`/`PUT`, `POINT`, `PMAP` | VGA graphics | PHP's GD extension (`\IMAGECREATE@`, …) for image files |
| `KEY`, `ON KEY`, `ON TIMER`, `ON PLAY`, `ON PEN`, `ON STRIG`, `ON COM` | Hardware event trapping | Poll `INKEY$` or `TIMER` in a loop |
| `BLOAD`, `BSAVE`, `INP`, `OUT`, `WAIT`, `CALL INTERRUPT`, `SADD` | Memory and hardware access | Files; the [console's](console.md) small `PEEK`/`POKE` emulation |
| `SHELL`, `CHAIN`, `COMMON`, `RUN` | The DOS process model | [`LOAD`](../extensions/load.md) to combine files; PHP's `\EXEC`, `\PROC_OPEN@`, … to run programs |
| `DEF FN` | Legacy | `FUNCTION` |
| `SLEEP` | Would block a web server worker | `\USLEEP(microseconds)` or `\SLEEP(seconds)` |
| `LPOS` | Printer position | — |
| `CLEAR`, `FRE`, `SETMEM`, `TRON`, `TROFF` | Memory management and debugging in the DOS runtime | — |
| `DATE$ =`, `TIME$ =` | Setting the system clock | — |
| `ENVIRON` statement | Changing the environment | `\PUTENV("NAME=value")` |
| `NAME`, `MKDIR`, `CHDIR`, `RMDIR`, `FILES`, `RESET`, `LOCK`, `UNLOCK`, `OPEN COM` | DOS file system and devices | See [Files](files.md#not-supported) |
| `BYVAL`, `SEG`, `CDECL`, `ALIAS` | Calls into other languages | [PHP functions](../extensions/php-functions.md) |
| `$INCLUDE`, `$DYNAMIC`, `$STATIC` metacommands | Ignored (they are comments) | [`LOAD`](../extensions/load.md) |

## Not yet supported

These may come in a later version:

- `ON ERROR RESUME NEXT` and `ON LOCAL ERROR GOTO` (QuickBASIC 7 / Visual Basic for DOS)
- Arithmetic in `CONST` values (`CONST SIZE = 2 * 40`); see [Variables](variables.md#const)
- `RETURN label`
- `PLAY` with `X` and `VARPTR$`

## Pitfall: unknown names with parentheses

As in QuickBASIC, a name followed by parentheses that is not a known function or `SUB` is taken to be an element of an implicit array. So `x = FRE(0)` or `IF INP(&H60) = 1 THEN …` compiles, but reads an array element that is always 0. A statement such as `FILES` or `RESET` gives "SUB FILES is not defined".
