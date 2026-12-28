# Calling PASIC from PHP

Every `SUB` and `FUNCTION` in a `.bas` file is also an ordinary PHP function. PHP code includes the file and calls the procedures:

```basic
' geometry.bas
FUNCTION Area# (w#, h#)
    Area# = w# * h#
END FUNCTION

SUB Grow (w#, h#, factor#)
    w# = w# * factor#
    h# = h# * factor#
END SUB
```

```php
<?php
include "geometry.bas";

echo pasic\area(3, 4.5), "\n";      // 13.5

$w = 2.0; $h = 3.0;
pasic\grow($w, $h, 1.5);           // changes $w and $h
echo "$w x $h\n";                  // 3 x 4.5

echo implode(", ", array_map('pasic\area', [1, 2], [10, 20])), "\n";
echo pasic\area(h: 2, w: 8), "\n"; // named arguments
```

## Including a `.bas` file

`include`, `require`, and their `_once` forms compile a `.bas` file, and opcache caches it like a PHP file. The procedures are defined when the file is compiled, before its module-level code runs. A library file with no module-level code only defines procedures.

A compile error in the file is a `ParseError`.

## Names

A procedure's PHP name is `pasic\` plus its name in lower case, without the type suffix:

| PASIC | PHP |
|---|---|
| `FUNCTION Area#` | `pasic\area` |
| `FUNCTION Label$` | `pasic\label` |
| `SUB Grow` | `pasic\grow` |

The names are the same wherever the file is included, so PHP code can rely on them. Because of this, two `.bas` files in one request cannot both define a procedure of the same name: the second is a compile error that names the first.

## Parameters

- Parameters are named like the BASIC parameters without the suffix: `w#` is `$w`. When two parameters would get the same name (`a$` and `a%`), the second is `$a2`.
- A PHP variable is passed by reference, so the procedure can change it, as in BASIC. Any other expression is passed by value.
- Each argument is converted to the parameter's type by the [rules for PHP values](php-functions.md#results): `"12"` becomes 12, `2.0` becomes the integer 2, `null` becomes 0 or `""`. A value that cannot be converted, such as `"many"` for a number, throws `PasicError` with code 13. A variable passed by reference keeps the converted value.
- `@` parameters take any PHP value as is.
- A record parameter takes a record object of its class, and the procedure changes that object ([Records in PHP](records.md#records-as-parameters)). Anything else is `PasicError` 13.
- Array parameters cannot be called from PHP yet.

## Return types

| PASIC | PHP return type |
|---|---|
| `FUNCTION x%`, `x&` | `int` |
| `FUNCTION x#`, `x!` | `float` |
| `FUNCTION x$` | `string` |
| `FUNCTION x@` | none (any value) |
| `SUB` | `void` |

PASIC has no Boolean. A "true" result is the integer -1, so PHP code should test it for truthiness (`if (pasic\isvalid($x))`), not compare it with `true` or `1`.

## Errors

A BASIC runtime error that the procedure does not trap with `ON ERROR` reaches PHP as a `PasicError` exception, whose `getCode()` is the BASIC error number. PHP exceptions thrown inside the procedure pass through unchanged. Stack traces, `getFile()`, and `getLine()` point into the `.bas` file.

```php
try {
    pasic\fib("many");
} catch (PasicError $e) {
    echo $e->getCode(), ": ", $e->getMessage(), "\n";   // 13: Type mismatch …
}
```

## Reflection

`ReflectionFunction` shows the parameters, whether they are by reference, the return type, and the `.bas` file with the start and end lines of the procedure. A PASIC program can even inspect its own procedures with PHP's Reflection API; see `examples/reflection.bas`. Records are classes, which reflection shows too ([Records in PHP](records.md#the-classes)).

## Shared state

A procedure called from PHP runs in the same request as everything else. It sees the module's `DIM SHARED` variables and the runtime's state, such as open files and the screen.
