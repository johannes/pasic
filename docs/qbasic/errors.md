# Error handling

## Same as QuickBASIC

```basic
ON ERROR GOTO Handler
result# = 10 / 0
PRINT "continues here"
END

Handler:
    PRINT "Error"; ERR; "in line"; ERL
    RESUME NEXT
```

- `ON ERROR GOTO label` installs a handler; `ON ERROR GOTO 0` removes it. Inside a handler, `ON ERROR GOTO 0` ends the program with the current error.
- `RESUME` retries the failing statement, `RESUME NEXT` continues after it, `RESUME label` continues at a label.
- `ERROR n` raises error `n`. `ERR` is the error number.
- The handler must be in module-level code. An error inside a `SUB` or `FUNCTION` runs the module's handler, and `RESUME` / `RESUME NEXT` continue inside the procedure.
- An error raised while the handler runs is not trapped; it ends the program.
- Leaving the handler without `RESUME` is error 19 (`No RESUME`); `RESUME` with no error is error 20.
- QuickBASIC's error numbers and messages: 5 (illegal function call), 6 (overflow), 9 (subscript out of range), 11 (division by zero), 13 (type mismatch), 52, 53, 55, 62, 75 (files), and so on. Numbers without a message give `Unprintable error`.

## Differences

### ERR$

`ERR$` is new: it is the error's description, for example `Division by zero`, `File not found: data.txt`, or the message of a PHP exception.

### ERL

`ERL` is the **physical line number** in the source file, counted from 1, even when the program has line numbers. In QuickBASIC it is the BASIC line number of the last numbered line before the error, or 0. Handlers that compare `ERL` with line numbers (`IF ERL = 1200 THEN …`) need to be changed.

### PHP exceptions

Errors from PHP, thrown by PHP functions, methods, or iterators that the program calls, are trapped by `ON ERROR` like BASIC errors:

| PHP exception | `ERR` |
|---|---|
| `TypeError` | 13 |
| `ArgumentCountError`, `ValueError` | 5 |
| `DivisionByZeroError` | 11 |
| other `ArithmeticError` | 6 |
| any other exception | 255 |

`ERR$` is the exception's message.

### Errors that reach PHP

An error that is not trapped ends the program with a PHP exception:

- BASIC errors become a `PasicError` (a subclass of PHP's `Error`). Its `getCode()` is the BASIC error number, and the file and line point into the `.bas` source.
- PHP exceptions pass through unchanged.

PHP code that includes a `.bas` file or [calls a PASIC procedure](../extensions/calling-from-php.md) can catch them with `try` / `catch`.

### Not yet supported

`ON ERROR RESUME NEXT` and `ON LOCAL ERROR GOTO` (from QuickBASIC 7 / Visual Basic for DOS) are compile errors. They are planned.

### Compile errors

Errors that QuickBASIC reports when it loads or runs a program (syntax errors, type mismatches, undefined labels, `NEXT without FOR`) are found before the program starts, all at once. On the command line they look like `file.bas:3:5: error: message`; in PHP they are a `ParseError`.
