# QuickBASIC compatibility

PASIC implements the general-purpose language of QuickBASIC 4.5 and QBasic 1.1. A typical QuickBASIC program compiles with few or no changes. The pages in this section go through the language area by area. Each one says what works as in QuickBASIC and then lists the differences.

| Page | Covers |
|---|---|
| [Source code](source.md) | Names, labels, line numbers, comments, metacommands |
| [Data types](types.md) | Suffixes, integer and floating-point sizes, literals, operators, overflow, number formatting |
| [Variables and arrays](variables.md) | `DEFtype`, `CONST`, scope, `SHARED`, `STATIC`, arrays, `TYPE` records, fixed-length strings |
| [Procedures](procedures.md) | `SUB`, `FUNCTION`, `DECLARE`, argument passing, `GOSUB` |
| [Control flow](control-flow.md) | `IF`, `SELECT CASE`, loops, `GOTO`, `ON … GOTO`, `END` |
| [Input and output](input-output.md) | `PRINT`, `PRINT USING`, `WRITE`, `INPUT`, `DATA` |
| [Files](files.md) | `OPEN` and the file statements and functions |
| [Error handling](errors.md) | `ON ERROR`, `RESUME`, `ERR`, `ERL`, error numbers |
| [Built-in functions](functions.md) | The intrinsic functions and how they differ |
| [Console programs](console.md) | `CLS`, `LOCATE`, `COLOR`, `INKEY$`, `PLAY`, `SOUND`, `PEEK`/`POKE` in the PHP CLI |
| [Not supported](unsupported.md) | Features that are left out, and what to use instead |

## The most important differences

These are the differences that most often matter when porting a program:

1. **Integers are 64 bits wide.** `INTEGER` and `LONG` are the same type. Programs that rely on overflow at 32767, or on 16-bit wrap-around, behave differently, unless they start with `OPTION TYPES QB`. [More](types.md#integers)
2. **`SINGLE` is `DOUBLE`.** Calculations are more precise, and `PRINT` shows up to 16 digits instead of 7, again unless `OPTION TYPES QB`. [More](types.md#floating-point-numbers)
3. **Graphics draw into PHP images.** `SCREEN 12`, `LINE`, `CIRCLE`, `PAINT` and the rest set the pixels of a GD image, which PHP can send or save; nothing is shown on a screen. They need PHP's gd extension. [More](graphics.md)
4. **The text screen and keyboard exist only in the PHP command line.** On a web server, `CLS`, `LOCATE`, `INKEY$`, and the other console statements are compile errors. `PRINT` and `INPUT` work everywhere. [More](console.md)
5. **No `COMMON`, `CHAIN`, or `SHELL`.** Use [`LOAD`](../extensions/load.md) and PHP functions. [More](unsupported.md)
6. **`ON ERROR` traps PHP exceptions as well.** `ERR$` gives a description, and `ERL` is the physical line in the file, even when the program has line numbers. [More](errors.md)
7. **`_` may be used in names**, and `_` at the end of a line continues the statement. [More](source.md)

## Extra words that are reserved

PASIC reserves a few words that QuickBASIC does not, so a QuickBASIC variable with one of these names must be renamed:

- `FOREACH`, `LOAD`, `METHOD`, `REMOVE`, and `FROMARRAY` start statements ([extensions](../extensions/index.md)). `APPEND`, which QuickBASIC reserves for `OPEN`, is a statement too.

- `GET`, `POST`, `COOKIE`, `SERVER`, and `GLOBAL` with a type suffix are [functions](../extensions/php-variables.md): a variable such as `server%` or `get$` cannot be read. Without a suffix (`post`) they are ordinary names.

`NEW`, `METHOD`, `ITEM`, `HASITEM`, `ARRAY`, `MAP`, and `TOARRAY` are functions only when they are followed by parentheses, so variables such as `new$` keep working; [an array](../extensions/arrays.md#names) named `item$()` keeps working too. `IN` (in `FOREACH … IN`) and `EACH` are not reserved.
