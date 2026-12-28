# Input and output

## Same as QuickBASIC

- `PRINT` with `;` and `,`: `;` joins items, `,` moves to the next 14-column zone, a `;` or `,` at the end suppresses the line end. Positive numbers are printed with a leading space, and every number with a trailing space.
- `TAB(n)` and `SPC(n)` in `PRINT`.
- `PRINT USING` with QuickBASIC's format characters: `#`, `.`, `,`, `+`, `-`, `$$`, `**`, `**$`, `^^^^`, `!`, `&`, `\ \`, and `_` to print the next character literally. A number that does not fit is printed with a leading `%`.
- `WRITE` prints values separated by commas, with strings in quotes.
- `INPUT ["prompt";|,] var, …` and `LINE INPUT ["prompt";] var$`. A wrong number of values or an invalid number prints `Redo from start` and asks again.
- `DATA`, `READ`, and `RESTORE [label]`. `DATA` lines can be anywhere in the module-level code, also after `END`.

## Differences

### Where output goes

`PRINT` writes to PHP's output, the same place as PHP's `echo`. On the command line that is the terminal; on a web server it is the response body, and PHP's output buffering (`ob_start()` and so on) applies.

Plain output is a stream of text, not a screen: lines are not wrapped at 80 columns, and there is no cursor to move. Programs that use `CLS`, `LOCATE`, `COLOR`, or `INKEY$` need the [console](console.md), which exists only in the PHP command line. A program switches from plain output to the screen when it first uses a console statement.

`TAB` and `SPC` count columns on the output stream, so they work in plain output as well (useful for text and `<pre>` in HTML).

### Where input comes from

`INPUT` and `LINE INPUT` read from standard input on the command line. When standard input ends, they raise error 62 (`Input past end of file`), which the program can trap.

On a web server there is no keyboard: input is empty, and the first `INPUT` raises error 62. Read the request with [`GET$`, `POST$`, and the other helpers](../extensions/php-variables.md) instead.

### LPRINT

`LPRINT` and `LPRINT USING` belong to the [console](console.md). They append to the file set by the `pasic.lpt1` ini setting.

### Opaque values

`PRINT` writes a PHP value held in an `@` variable as PHP's `echo` does: numbers without the blanks BASIC puts around them (`42`, `2.5`, `1.0E+100`), `null` and `false` as nothing, `true` as `1`, and objects through their `__toString` method. An array prints `Array` with PHP's warning, and an object without `__toString` is a PHP `Error` (ERR 255). For a BASIC-style number, assign it to a typed variable first (`n% = v@`); for a look inside arrays and objects, use `\PRINT_R(v@)` or `\VAR_DUMP(v@)`.

`WRITE` writes an `@` value as a field that `INPUT #` reads back as the same value, by its PHP type: a string in quotes (`"007"` stays a string), a number in `WRITE`'s number format, `true` and `false` as `-1` and `0`, `null` as an empty field, and an object through `__toString`, in quotes. An array or another object is error 13.

In `PRINT USING`, the field decides how an `@` value converts, as the type of a variable does in an assignment: a numeric field (`#`, `**`, `$$`, `^^^^`) takes it as `n# = v@` would (numeric strings work, `null` is 0, `true` is -1), a string field (`!`, `\  \`, `&`) as `s$ = v@` would (`null` is `""`, `true` is `"-1"`). A value that does not convert is error 13:

```basic
PRINT USING "& costs ##.##"; ITEM@(row@, "name"); ITEM@(row@, "price")   ' "9.5" or 9.5
```
