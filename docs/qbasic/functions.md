# Built-in functions

## Available functions

These work as in QuickBASIC, with the differences noted in the last column.

| Group | Functions | Differences |
|---|---|---|
| Numeric | `ABS`, `SGN`, `INT`, `FIX`, `CINT`, `CLNG`, `CDBL`, `CSNG`, `SQR`, `EXP`, `LOG`, `SIN`, `COS`, `TAN`, `ATN`, `RND` | All calculations are in double precision, and `CSNG` returns a double. `CINT` and `CLNG` round half to even and accept the whole 64-bit range. `RND` has a different sequence ([Control flow](control-flow.md#randomize-and-rnd)). |
| Conversion | `STR$`, `VAL`, `HEX$`, `OCT$`, `CHR$`, `ASC` | Numbers have up to 16 digits ([Data types](types.md#floating-point-numbers)). `HEX$`/`OCT$` of large negative numbers have 64-bit results. |
| Strings | `LEN`, `LEFT$`, `RIGHT$`, `MID$`, `INSTR`, `LCASE$`, `UCASE$`, `LTRIM$`, `RTRIM$`, `SPACE$`, `STRING$` | They work on bytes. `LCASE$`/`UCASE$` change only `A`–`Z`. |
| Binary data | `MKI$`, `MKL$`, `MKS$`, `MKD$`, `CVI`, `CVL`, `CVS`, `CVD`, `MKSMBF$`, `MKDMBF$`, `CVSMBF`, `CVDMBF` | A value too large for the format gives error 6. |
| Files | `EOF`, `LOF`, `LOC`, `SEEK`, `FREEFILE`, `FILEATTR`, `INPUT$` | See [Files](files.md). |
| Memory | `FRE(x)` | Any argument gives the bytes PHP may still allocate under `memory_limit`, at most 2147483647. |
| Arrays | `LBOUND`, `UBOUND` | — |
| Errors | `ERR`, `ERL`, `ERR$` | `ERL` is the physical line; `ERR$` is new ([Error handling](errors.md)). |
| Date and time | `TIMER`, `DATE$`, `TIME$` | Read only: `DATE$ = …` and `TIME$ = …` do not set the system clock. |
| Environment | `ENVIRON$`, `COMMAND$` | See below. |
| `PRINT` only | `TAB`, `SPC` | — |
| `DRAW` and `PLAY` | `VARPTR$` | Passes the variable's value, not its address ([Graphics](graphics.md)). |
| Console only | `INKEY$`, `CSRLIN`, `POS`, `PLAY(n)`, `PEEK`, `VARPTR`, `VARSEG` | Only in the PHP command line ([Console programs](console.md)). |

The `$` in a string function's name is required, as in QuickBASIC. `ERR%` and `ERL%` are accepted as spellings of `ERR` and `ERL`.

### ENVIRON$ and COMMAND$

- `ENVIRON$("NAME")` reads the process environment (on a web server, the server's environment). `ENVIRON$(n)` gives the n-th `NAME=value` entry.
- The `ENVIRON "NAME=value"` statement sets a variable, through PHP's `putenv()`; `ENVIRON "NAME="` removes it. A string without `=` gives error 5. Programs started later, for example with `\EXEC`, see the change.
- `COMMAND$` is the command-line arguments after the program name, separated by spaces. Unlike QuickBASIC, their case is kept. On a web server it is empty.

## Functions that are not available

| Function | Instead |
|---|---|
| `SETMEM` | `\MEMORY_GET_USAGE%()` |
| `LPOS` | — |
| `SADD` | — |
| `INP`, `STICK`, `STRIG`, `PEN`, `IOCTL$`, `ERDEV`, `ERDEV$` | — |
| `ROUND` and other functions QuickBASIC never had | PHP: `\ROUND#(x#, 2)`, `\STR_PAD$(…)`, `\SPRINTF$(…)`, … |

**Watch out:** as in QuickBASIC, a name followed by parentheses that is not a function or a `SUB` is an array element. A program that uses `SETMEM(0)` or `INP(&H60)` therefore compiles, but reads an element of an implicit array, which is 0.

PHP's thousands of functions are available with a `\` in front of the name. See [PHP functions](../extensions/php-functions.md).
