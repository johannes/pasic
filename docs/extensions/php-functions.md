# PHP functions and constants

## Calling PHP functions

A `\` in front of a name calls the PHP function of that name. The type suffix says which BASIC type the result is converted to; it is not part of the PHP name:

```basic
length% = \STRLEN%("Hello")              ' strlen()
text$ = \STR_REPEAT$("ab", 3)            ' str_repeat()
root# = \SQRT#(2)
parts@ = \EXPLODE@(",", "a,b,c")         ' @: keep the PHP array as it is
greeting$ = \App\Text\GREET$("Ann")      ' a function in a namespace

\PRINTF("%05.1f" + CHR$(10), 3.14159)     ' a statement: the result is discarded
\SESSION_START
```

- Names are always fully qualified. There is no `use`, and an unqualified name such as `STRLEN%(…)` is a BASIC function or array, never PHP.
- PHP's function names are case-insensitive, like BASIC's.
- A call used as a value needs a suffix. As a statement, the parentheses can be left out when there are no arguments.
- Functions are looked up when the call runs, so functions from a PHP file that the program [loads](load.md) later work. An unknown function is a PHP `Error` (ERR 255).
- `\` between two values is still integer division: `a% \ b%` divides, `a% = \ABS%(b%)` calls PHP.

### Arguments

| BASIC argument | What PHP receives |
|---|---|
| Number or string | Its value: `int`, `float`, or `string`. PHP cannot change the BASIC variable. |
| `@` variable | The PHP value. If the PHP parameter is by reference, PHP can change the variable, for example the `$matches` of `preg_match()`. |
| Whole array `a()` | A `PasicArray` object that works on the array's elements (below). |
| Record | The record's object (`pasic\<TYPE>`). PHP sees and changes the BASIC variable; see [Records in PHP](records.md). |

```basic
found% = \PREG_MATCH%("/(\d+)-(\d+)/", "call 555-1234", m@)
PRINT \IMPLODE$(" / ", m@)       ' 555-1234 / 555 / 1234
PRINT ITEM$(m@, 2)                ' 1234
```

PHP's -1/0 convention for truth is BASIC's: PASIC has no Boolean, so pass `-1` or `0` where PHP expects `bool`. PHP converts them as usual (`-1` is true).

### Results

The result is converted to the type of the suffix. The conversion is strict: anything that would lose information is error 13 (`Type mismatch`) with a description of the value.

| PHP value | `%` / `&` | `#` / `!` | `$` | `@` |
|---|---|---|---|---|
| `null` | 0 | 0 | `""` | `null` |
| `true` / `false` | -1 / 0 | -1 / 0 | `"-1"` / `"0"` | as is |
| integer | as is | converted | as text | as is |
| float | only if integral and in range | as is | as text | as is |
| numeric string | converted | converted | as is | as is |
| other string | error 13 | error 13 | as is | as is |
| array, resource | error 13 | error 13 | error 13 | as is |
| object | error 13 | error 13 | if it has `__toString` | as is |
| `PasicArray` | — | — | — | as is |

To keep a value of any kind, use `@`. See [PHP values](opaque-values.md).

### Exceptions

Exceptions thrown by a PHP function propagate. `ON ERROR` traps them like BASIC errors: `ERR` is 13 for a `TypeError`, 5 for an `ArgumentCountError` or `ValueError`, 11 for `DivisionByZeroError`, 6 for another `ArithmeticError`, and 255 for anything else. `ERR$` is the exception's message. See [Error handling](../qbasic/errors.md#php-exceptions).

## PHP constants

PHP constants are imported with `CONST`. They cannot be used anywhere else:

```basic
CONST MAXINT% = \PHP_INT_MAX
CONST EOL$ = \PHP_EOL
CONST FETCH.ASSOC% = \PDO::FETCH_ASSOC          ' class constant
CONST LEVEL% = \App\Config::LEVEL              ' class in a namespace
CONST CARTCLASS$ = \Shop\Cart::class           ' the class name as a string
CONST DEBUG% = \APP_DEBUG                       ' defined by a PHP file

PRINT "Max:"; MAXINT%; EOL$;
```

- Constants that are fixed for the PHP build (`PHP_INT_MAX`, `PHP_EOL`, `E_ALL`, constants of built-in classes such as `PDO::FETCH_ASSOC`) are replaced by their value when the program is compiled. The BASIC constant takes the PHP constant's type; `true` and `false` become -1 and 0.
- Other constants, such as those that a loaded PHP file defines with `define()` or a user class's constants, are looked up each time they are used, and converted to the type of the BASIC constant's suffix. An undefined constant is error 5.
- `::` is written without blanks. Enum cases are objects, so they cannot be constants.
- A constant cannot be `@`.

## Arrays

A BASIC array passed to PHP as `a()` arrives as a `PasicArray` object. It works on the array itself, so PHP sees the current values and its changes are visible to BASIC:

```php
function scale(PasicArray $a, float $f): void {
    foreach ($a as $i => $v) {
        $a[$i] = $v * $f;
    }
}
```

```basic
DIM prices#(1 TO 3)
\SCALE(prices#(), 1.19)
```

| `PasicArray` | Meaning |
|---|---|
| `$a[$i]` | Element of a one-dimensional array (read and write) |
| `$a->get($i, $j, …)`, `$a->set($value, $i, $j, …)` | Element of any array |
| `count($a)` | Number of elements |
| `$a->dimensions()`, `$a->lbound($dim = 1)`, `$a->ubound($dim = 1)` | The bounds |
| `foreach ($a as $sub => $v)`, `$a->toArray()` | `[subscript => value]`, nested per dimension |

Values written from PHP are converted to the array's type by the rules above. A subscript outside the bounds is a `PasicError` with code 9. Appending and `unset()` are not possible, because the bounds are fixed. The elements of an array of records are the [record objects](records.md#arrays-of-records); assigning one copies the fields.

A BASIC array is not a PHP array: there is no automatic conversion between the two. Use [`TOARRAY@` and `FROMARRAY`](arrays.md#basic-arrays-and-php-arrays-toarray-fromarray) to copy between the two, or [`FOREACH`](foreach.md).
