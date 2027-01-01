# Variables and arrays

## Same as QuickBASIC

- Variables do not need to be declared. They start as 0 or `""`.
- `a`, `a$`, `a%`, and the array `a()` are different variables.
- `DEFINT`, `DEFDBL`, `DEFSTR`, `DEFLNG`, and `DEFSNG` with letter ranges (`DEFINT A-Z`) set the type of names without a suffix. They apply to the rest of the file.
- `DIM x AS INTEGER | LONG | SINGLE | DOUBLE | STRING | STRING * n | typename` declares a variable without a suffix.
- Scope:
  - variables in module-level code belong to the module;
  - variables in a `SUB` or `FUNCTION` are local, unless the module declares them with `DIM SHARED` or the procedure lists them with `SHARED`;
  - `STATIC` (as a statement, or `SUB name STATIC`) keeps local values between calls.
- `SWAP a, b` exchanges two variables, array elements, or record fields of the same type.
- `CLEAR` closes all files and sets every variable of the module-level code back to 0 or `""`: records get new empty values, static arrays keep their size with every element reset, and dynamic arrays are erased until the next `REDIM`. It is only allowed in module-level code. The memory arguments (`CLEAR , , stack`) are accepted and ignored. Unlike QuickBASIC, `CLEAR` does not reset the `GOSUB` return stack or the `STATIC` variables of procedures.

## CONST

`CONST name = value[, name = value …]` works as in QuickBASIC. The value is a constant expression: literals, other constants, arithmetic (`+ - * / \ MOD ^`), comparisons, logical operators, and strings joined with `+`, as in `CONST COLS = 80, CELLS = COLS * 25`. It is computed when the program is compiled; one that would fail at run time (division by zero, overflow) is the compile error "CONST value must be a constant expression". Functions, such as `LEN` or `CHR$`, are not allowed in `CONST`, as in QuickBASIC.

A constant can also take its value from a PHP constant, for example `CONST EOL$ = \PHP_EOL` (see [PHP functions and constants](../extensions/php-functions.md#php-constants)).

## Arrays

Same as QuickBASIC:

- `DIM a(10)`, `DIM a(1 TO 10)`, `DIM grid(5, 5)`, `DIM grid(1 TO 3, 0 TO 4)`, with any number of dimensions.
- `OPTION BASE 0` (the default) or `OPTION BASE 1`, before the first array declaration.
- `OPTION TYPES QB` gives the file QuickBASIC's 16-bit `INTEGER`, 32-bit `LONG`, and single-precision `SINGLE` (see [Data types](types.md#option-types-qb)).
- An array used without `DIM` has the bounds 0 to 10 in each dimension.
- `LBOUND(a[, dim])` and `UBOUND(a[, dim])`.
- An array whose `DIM` has constant bounds is static; with variable bounds, or created with `REDIM`, it is dynamic.
- `REDIM` changes a dynamic array and clears it. `ERASE` clears a static array and frees a dynamic one.
- A subscript outside the bounds is error 9 (`Subscript out of range`).
- Whole arrays are passed to procedures as `a()`.

Differences:

- **No size limits.** There is no 64 KB limit per array and no need for `/AH` ("huge" arrays). An array can be as large as PHP's memory allows.
- **`REDIM PRESERVE`** (from QuickBASIC 7 / Visual Basic for DOS) is supported. It keeps the elements whose subscripts exist in both the old and the new bounds, matched by subscript. The number of dimensions cannot change.
- **`FOREACH`** walks an array without writing the bounds: `FOREACH v IN a()`. See [FOREACH](../extensions/foreach.md).
- **PHP code can see the array.** A whole array passed to a PHP function arrives as a `PasicArray` object, which works on the same elements. See [Calling PHP functions](../extensions/php-functions.md#arrays).
- An `@` array (`DIM rows@(10)`) holds PHP values.

## TYPE records

Same as QuickBASIC:

```basic
TYPE Account
    owner AS STRING * 20
    balance AS DOUBLE
    opened AS DateRec       ' a nested record
END TYPE

DIM acc AS Account
DIM all(100) AS Account
acc.owner = "Ann"
all(1) = acc                ' copies the whole record
PRINT LEN(acc)              ' size in bytes, as for a file record
```

- Fields can be `INTEGER`, `LONG`, `SINGLE`, `DOUBLE`, `STRING * n`, or another record type. Variable-length `STRING` fields are not allowed, as in QuickBASIC.
- Records and arrays of records can be passed to procedures and written to files with `PUT` and read with `GET`.
- Assigning a record copies it.

Extension: every `TYPE` is a PHP class, and records can be passed to PHP, made by PHP, and filled by `PDO::fetchObject`. See [Records in PHP](../extensions/records.md).

## Fixed-length strings

`DIM s AS STRING * n` and `STRING * n` fields work as in QuickBASIC: a fixed-length string always has `n` bytes. It starts as `n` NUL bytes (`CHR$(0)`); an assignment pads with spaces or cuts off the rest. `LSET` and `RSET` align text within it.

## Variables and PHP

Module-level variables are PHP global variables with the same name, including the suffix (for example `${'COUNT%'}` in PHP). This is how [`GLOBAL$`](../extensions/php-variables.md) and PHP files loaded with [`LOAD`](../extensions/load.md) share data with the program. Local variables of procedures are not visible to PHP.
