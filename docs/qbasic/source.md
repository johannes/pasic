# Source code

## Same as QuickBASIC

- Source files are plain text with the extension `.bas`. Line endings may be LF or CR LF.
- Keywords, variable names, procedure names, and labels are not case-sensitive.
- Statements are separated by line ends or `:`.
- `REM` and `'` start a comment that runs to the end of the line.
- `?` is short for `PRINT`.
- `LET` is optional.
- Names start with a letter and may contain letters, digits, and `.`, followed by an optional type suffix (`$ % & ! #`).
- String literals are written in double quotes and cannot span lines. There are no escape sequences: write `CHR$(34)` for a quote.
- Labels are a name followed by `:` at the start of a line (`Start:`), or a line number at the start of a line (`100 PRINT "x"`).

## Differences

### Line numbers are labels

Line numbers are optional, as in QuickBASIC, and a line number is simply a label. Numbered lines do not need to be in order, and a program may mix numbered and unnumbered lines. `GOTO 100`, `GOSUB 100`, `IF x THEN 100`, and `RESTORE 100` all work.

`ERL` is the physical line number in the file, not the BASIC line number (see [Error handling](errors.md)).

### Underscores

- `_` may be used in names, for example `total_count%`. QuickBASIC does not allow this. PASIC needs it for PHP names such as `\PHP_INT_MAX` and `\STR_REPEAT$`.
- A `_` at the end of a line continues the statement on the next line (as in Visual Basic and QuickBASIC 7):

  ```basic
  total# = price# * quantity% _
         + shipping#
  ```

### A PHP guard header

Without the PASIC extension, PHP sends a `.bas` file out as text, source code and all. A web server that runs PHP without PASIC (a missing `extension=` line, another PHP version) would publish your program. To guard against this, a file can start with a line that PHP runs and PASIC skips:

```basic
<?php http_response_code(500); exit("This program requires PASIC."); __halt_compiler(); ?>
PRINT "Hello from PASIC"
```

Run without the extension, PHP answers with status 500 and the message, and `__halt_compiler()` stops it before the BASIC code. With PASIC, the program starts on the line after the header.

- The header must be the very first thing in the file, before any blank line.
- `<?` works instead of `<?php`, and the closing `?>` is optional. Whitespace and line breaks are allowed anywhere between the parts, and the words are case-insensitive, as in PHP.
- Before `__halt_compiler();`, the header may have `exit("message");` (or `die`, with a string in single or double quotes) and `http_response_code(code);`, in any order. Both are optional; `__halt_compiler();` alone stops PHP without a message.
- Nothing else is allowed in it, not even a PHP comment: anything else is a compile error.

### Metacommands are ignored

Metacommands are comments in QuickBASIC, and PASIC treats them as comments without acting on them:

| Metacommand | In PASIC |
|---|---|
| `REM $INCLUDE: 'file.bi'` | Ignored. Use [`LOAD "file.bas"`](../extensions/load.md). A file that holds only `DECLARE` lines is not needed, because PASIC sees the whole program. |
| `REM $DYNAMIC`, `REM $STATIC` | Ignored. Arrays are static when `DIM` has constant bounds and dynamic otherwise, as in QuickBASIC without a metacommand. |

### The backslash

`\` is integer division, as in QuickBASIC. In front of a name (in the position of a value, not between two values) it starts a [PHP function call or constant](../extensions/php-functions.md):

```basic
q% = a% \ b%            ' integer division
n% = \STRLEN%(name$)    ' PHP function strlen()
```

### Files and the QuickBASIC IDE

PASIC reads source as text. Files saved by QuickBASIC in its binary "fast load" format must be saved again as text. The `DECLARE` lines that the QuickBASIC IDE adds are accepted and checked, but not needed.
