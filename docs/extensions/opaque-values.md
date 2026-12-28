# PHP values (`@`)

The suffix `@` marks a variable that holds a PHP value of any kind: an array, an object, `null`, a Boolean, a resource, or a plain number or string. BASIC does not look inside the value; it stores it and passes it on.

```basic
rows@ = \JSON_DECODE@(json$, -1)        ' a PHP array
db@ = NEW@("PDO", "sqlite::memory:")    ' an object
handle@ = \FOPEN@("data.csv", "r")      ' a resource
nothing@ = \ERROR_GET_LAST@()           ' maybe null
```

## What you can do with `@` values

- Assign them to other `@` variables, store them in `@` arrays (`DIM rows@(100)`), and pass them to and return them from `SUB`s and `FUNCTION`s (`FUNCTION Load@ (path$)`).
- Pass them to PHP functions, which receive the original value.
- Call methods on objects with [`METHOD`](objects.md), and walk arrays and iterators with [`FOREACH`](foreach.md).
- Assign them to a typed variable, which converts the value by the [result rules](php-functions.md#results): `n% = count@`, `s$ = name@`. A value that does not convert is error 13.
- Assign a number or string to them: `v@ = 42`, `v@ = "text"`.

## What you cannot do

- Arithmetic, comparisons, and string operations: `a@ + 1` and `a@ = b@` are compile errors (type mismatch). Convert first, or use PHP: `\IS_NULL%(v@)`, `\IN_ARRAY%(x$, list@)`.
- `PRINT` an `@` value directly. Convert it first (`PRINT s$` after `s$ = v@`), or use `\PRINT_R(v@)` or `\VAR_DUMP(v@)`.
- Read an element of a PHP array by key. Use `FOREACH`, or a PHP function such as `\ARRAY_KEY_EXISTS%` or `\IMPLODE$`. Direct access is planned.
- Use an `@` value as a `CONST`, a record field, or a file record.

## Lifetime

PHP values follow PHP's rules: arrays are copied when changed (so `b@ = a@` gives an independent copy), objects are shared (so `b@ = a@` refers to the same object), and a value is freed when the last variable that holds it goes away. An object's destructor runs then. `@` variables start as `null`.
