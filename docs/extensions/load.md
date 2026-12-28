# LOAD

`LOAD` brings another file into a program. It replaces QuickBASIC's `$INCLUDE`, `COMMON`, and multi-module programs, and it loads PHP code too. The file extension decides what happens:

```basic
LOAD "geometry.bas"     ' a PASIC library: SUBs, FUNCTIONs, TYPEs, CONSTs
LOAD "helpers.php"      ' a PHP file: its functions and classes
```

## Common rules

- A relative path is relative to the directory of the file that contains the `LOAD`.
- Each file is loaded once. A second `LOAD` of the same file does nothing.
- Errors in a loaded file name that file.

## BASIC libraries (`.bas`)

A library is read when the program is compiled, and its declarations become part of the program at the `LOAD` statement:

```basic
' shapes.bas
TYPE Point
    x AS DOUBLE
    y AS DOUBLE
END TYPE
CONST PI# = 3.141592653589793
DIM SHARED created%

FUNCTION Distance# (a AS Point, b AS Point)
    created% = created% + 1
    Distance# = SQR((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2)
END FUNCTION
```

```basic
' main.bas
LOAD "shapes.bas"
DIM p AS Point, q AS Point
q.x = 3: q.y = 4
PRINT Distance#(p, q); created%
```

- A library may contain only `SUB`, `FUNCTION`, `DECLARE`, `TYPE`, `CONST`, `DEFtype`, `DIM SHARED`, and further `LOAD` statements. It has no module-level code of its own, so no labels, `DATA`, or `ON ERROR` at module level.
- The `LOAD` must be at module level, outside blocks such as `IF`.
- The program and its libraries share one set of names: procedures, types, constants, and `DIM SHARED` variables are visible on both sides. A name defined twice is a compile error.
- `DEFtype` statements apply only to the file they are in.
- A library that loads itself, directly or indirectly, and a missing file are compile errors.
- On PHP, libraries are read through PHP's streams.

## PHP files (`.php`)

A PHP file is loaded when the `LOAD` statement runs, like PHP's `require_once`:

```basic
LOAD "vendor/autoload.php"          ' Composer: classes for NEW and METHOD
LOAD "helpers.php"
PRINT \FORMAT_PRICE$(12.5)          ' a function from helpers.php
```

- If the path is not found relative to the program's directory, PHP's `include_path` is searched.
- A missing file is error 53 (`File not found`). Exceptions thrown by the file propagate.
- The file runs in the scope of the `LOAD` statement: at module level, PHP code in the file sees the program's module-level variables as PHP globals.

PHP files run with all the rights of PHP. PASIC is not a sandbox.

## From PHP

PHP code can also `include` or `require` a `.bas` file. A complete program runs; a library defines its procedures. See [Calling PASIC from PHP](calling-from-php.md).
