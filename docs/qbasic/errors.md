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
- The handler of `ON ERROR GOTO` is in module-level code (for handlers in procedures, see [ON LOCAL ERROR](#on-local-error-goto)). An error inside a `SUB` or `FUNCTION` runs the module's handler, and `RESUME` / `RESUME NEXT` continue inside the procedure.
- An error raised while the handler runs is not trapped; it ends the program.
- Leaving the handler without `RESUME` is error 19 (`No RESUME`); `RESUME` with no error is error 20.
- The error numbers and messages are QuickBASIC's (see [the table](#error-numbers)). `ERROR n` with a number that has no message gives `Unprintable error`.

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

### ON ERROR RESUME NEXT

From QuickBASIC 7 and Visual Basic for DOS: after `ON ERROR RESUME NEXT`, a failing statement is skipped and the program goes on with the next one. `ERR` keeps the error number until the next error or `RESUME`, so the program can check it:

```basic
ON ERROR RESUME NEXT
KILL "old.tmp"
IF ERR = 53 THEN PRINT "nothing to delete"
ON ERROR GOTO 0
```

In module-level code it applies to the whole program, like `ON ERROR GOTO`: an error inside a procedure skips the failing statement in the procedure. Inside a `SUB` or `FUNCTION` it is local to the procedure (see below).

### ON LOCAL ERROR GOTO

From QuickBASIC 7: a `SUB` or `FUNCTION` can handle its own errors, with a handler label inside the procedure:

```basic
FUNCTION SafeDivide# (a#, b#)
    ON LOCAL ERROR GOTO Failed
    SafeDivide# = a# / b#
    EXIT FUNCTION
Failed:
    SafeDivide# = 0
    RESUME NEXT
END FUNCTION
```

- The handler sees the procedure's local variables. `RESUME`, `RESUME NEXT`, and `RESUME label` (a label in the procedure) work as in a module-level handler.
- `ON LOCAL ERROR GOTO 0` turns it off; inside the handler, it passes the error on to the caller. `ON LOCAL ERROR RESUME NEXT` and `ON ERROR RESUME NEXT` skip failing statements in this procedure only.
- When the local handler is off, errors go to the module's handler as usual. An error inside the local handler goes to the caller, where the module's handler or the caller's own local handler can catch it.
- Each call of the procedure starts with no local handler. `EXIT SUB` or `EXIT FUNCTION` in the handler leaves the procedure; `ERR` keeps its value.
- In module-level code, `ON LOCAL ERROR` is the same as `ON ERROR`. `ON ERROR GOTO label` inside a procedure still installs a module-level handler, as in QuickBASIC 4.5.

### Compile errors

Errors that QuickBASIC reports when it loads or runs a program (syntax errors, type mismatches, undefined labels, `NEXT without FOR`) are found before the program starts, all at once. On the command line they look like `file.bas:3:5: error: message`; in PHP they are a `ParseError`.

## Error numbers

`ERR$` gives the message, sometimes with details such as a file name. The numbers that PASIC itself raises are in bold; the others exist so that `ERROR n` and handlers written for QuickBASIC give the same messages.

| `ERR` | Message | `ERR` | Message |
|---|---|---|---|
| 1 | NEXT without FOR | 38 | Array not defined |
| 2 | Syntax error | 40 | Variable required |
| 3 | **RETURN without GOSUB** | 50 | FIELD overflow |
| 4 | **Out of DATA** | 51 | **Internal error** |
| 5 | **Illegal function call** | 52 | **Bad file name or number** |
| 6 | **Overflow** | 53 | **File not found** |
| 7 | **Out of memory** | 54 | **Bad file mode** |
| 8 | Label not defined | 55 | **File already open** |
| 9 | **Subscript out of range** | 56 | FIELD statement active |
| 10 | **Duplicate definition** | 57 | **Device I/O error** |
| 11 | **Division by zero** | 58 | **File already exists** |
| 12 | Illegal in direct mode | 59 | **Bad record length** |
| 13 | **Type mismatch** | 61 | Disk full |
| 14 | Out of string space | 62 | **Input past end of file** |
| 16 | String formula too complex | 63 | **Bad record number** |
| 17 | Cannot continue | 64 | **Bad file name** |
| 18 | Function not defined | 67 | **Too many files** |
| 19 | **No RESUME** | 68 | Device unavailable |
| 20 | **RESUME without error** | 69 | Communication-buffer overflow |
| 24 | Device timeout | 70 | **Permission denied** |
| 25 | **Device fault** | 71 | Disk not ready |
| 26 | FOR without NEXT | 72 | Disk-media error |
| 27 | Out of paper | 73 | **Advanced feature unavailable** |
| 29 | WHILE without WEND | 74 | Rename across disks |
| 30 | WEND without WHILE | 75 | **Path/File access error** |
| 33 | Duplicate label | 76 | **Path not found** |
| 35 | Subprogram not defined | 255 | **PHP exception** (PASIC; see [above](#php-exceptions)) |
| 37 | Argument-count mismatch | | |

Errors that QuickBASIC reports while running, such as `NEXT without FOR` or `Label not defined`, are compile errors in PASIC.
