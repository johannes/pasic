# PHP array access

Status: implemented (Zend backend). User documentation: docs/extensions/arrays.md. Relates to DESIGN.md sections 8.1 (conversions), 9 (`@` values), 12 (BASIC arrays), 12.1 (`PasicArray`), docs/FOREACH.md, and docs/METHOD.md.

## Motivation

PHP data is mostly arrays: decoded JSON, database rows, configuration, `$_GET`-style maps, results of `explode()` and `preg_match()`. PASIC could hold them in `@` values and walk them with `FOREACH`, but it could not:

- read one element by key: `row["city"]` needed a loop over all columns;
- change an element, append to a list, or remove a key;
- build an array to pass to PHP: `PDOStatement::execute([$a, $b])`, `json_encode()`, `http_build_query()` needed PHP helper functions;
- test whether a key exists without a `\ARRAY_KEY_EXISTS%` call.

This design adds a small set of intrinsics with QuickBASIC's usual shape: a typed function to read, a statement form to write, like `MID$` and `MID$(…) =`. They compile to PHP's own array opcodes, so they are as fast as PHP code and work on `ArrayAccess` objects too.

## Summary

| Form | Meaning | PHP |
|---|---|---|
| `ITEM<suffix>(container@, key [, key …])` | Read an element; nested keys walk into nested arrays | `$c[k1][k2] ?? null`, converted |
| `ITEM[suffix](container@, key [, key …]) = value` | Write an element, creating nested arrays as needed | `$c[k1][k2] = value` |
| `APPEND container@ [, key …], value` | Append | `$c[k1][] = value` |
| `HASITEM%(container@, key [, key …])` | -1 if the element exists and is not `null` | `isset($c[k1][k2])` |
| `REMOVE container@, key [, key …]` | Remove an element | `unset($c[k1][k2])` |
| `ARRAY@()`, `ARRAY@(v1, v2, …)` | A new list | `[v1, v2, …]` |
| `MAP@(k1, v1, k2, v2, …)` | A new map from key/value pairs | `[k1 => v1, k2 => v2, …]` |
| `TOARRAY@(a())` | A BASIC array as a PHP array (a copy) | like `PasicArray::toArray()`, records copied |
| `FROMARRAY a(), source@` | Fill a BASIC array from a PHP list or map (`REDIM` to fit) | — |

`COUNT`, `ARRAY_KEYS`, `IN_ARRAY`, `ARRAY_MERGE`, sorting, and so on stay ordinary PHP calls (`\COUNT%(a@)`).

## Reading: ITEM

```basic
row@ = \JSON_DECODE@(json$, -1)          ' {"city": "Berlin", "tags": ["a", "b"]}
city$ = ITEM$(row@, "city")
first$ = ITEM$(row@, "tags", 0)          ' $row["tags"][0]
n% = \COUNT%(ITEM@(row@, "tags"))
```

- The suffix is the result type, as for PHP calls; it is required. The value converts by the rules of section 8.1: `null` gives 0 or `""`, numeric strings convert to numbers, arrays and objects only to `@`, and so on. A failed conversion is error 13.
- **Missing keys give `null`**, so 0 or `""`, the same rule as the superglobal helpers (`GET$`). There is no warning (PHP's `??` behavior, opcode `FETCH_DIM_IS`). Code that must tell a missing key from an empty value uses `HASITEM%` or `ITEM@` with `\IS_NULL%`.
- **Nested keys** walk into nested arrays; a missing level gives `null`, not an error.
- **Keys** are strings or integers, as in PHP. A `$` expression is a string key and a `%`/`&` expression an integer key; PHP turns numeric strings such as `"5"` into integer keys, as always. `@` values are keys as they are (a key from `FOREACH`). A `#`/`!` key is a compile error (PHP would truncate it with a deprecation notice): use `CINT`.
- **Containers**: PHP arrays, and objects that implement `ArrayAccess` (`ArrayObject`, `PasicArray`, framework collections), whose `offsetExists` and `offsetGet` are called, as for `??`. Strings are not containers (PHP's string offsets): `ITEM$(s$, 1)` is a compile error for a `$` operand, and error 13 for a string held in `@`. Only the container itself is checked; a string at an inner level gives PHP's string offset. Other values (`null`, numbers) give `null` for reading, as in PHP; objects without `ArrayAccess` raise PHP's `Error` (ERR 255).
- The container is any `@` expression, also a call: `ITEM$(\PARSE_URL@(u$), "host")`.

## Writing: ITEM(...) = and APPEND

```basic
ITEM(config@, "db", "host") = "localhost"   ' creates $config["db"] if missing
ITEM(config@, "db", "port") = 5432
APPEND list@, "appended"                     ' $list[] = ...
APPEND config@, "hosts", h$                  ' $config["hosts"][] = h$
ITEM(matrix@, i%, j%) = x#
```

- The container must be an `@` variable or an `@` array element `rows@(i)`, not an expression: like any assignment, the write changes that variable. PHP's copy-on-write applies: an array that was copied from another variable is separated on the first write, so writes never change a copy elsewhere. That is the same value semantics as PASIC's own arrays.
- The value is stored as its PHP value: integers, doubles, and strings as such, `@` values as is. A fixed-length string is stored with its padding. A record is stored as a copy of its object, as `x@ = record` does. BASIC arrays cannot be stored (compile error): use `TOARRAY@(a())` or pass `a()` to make a `PasicArray`. A suffix on `ITEM` converts the value to that type first (`ITEM%(…) = 2.6` stores 3).
- A variable that holds `null` becomes an array on the first write, as in PHP (`$x[] = 1` on `null`). Writing into a scalar (number, string) is error 13, unlike PHP, which writes into a string's characters and raises an `Error` for numbers.
- `APPEND` is a statement of its own rather than an empty last key (`ITEM(a@,) = v`): it reads better, and the argument parser needs no empty arguments. Its last argument is the value; the ones between the container and the value are keys.
- `ArrayAccess` objects receive `offsetSet` (key `null` for `APPEND`); writes through nested keys on objects work only if `offsetGet` returns by reference, as in PHP (otherwise PHP's notice "Indirect modification" applies).

## Testing and removing: HASITEM%, REMOVE

```basic
IF HASITEM%(row@, "email") THEN PRINT ITEM$(row@, "email")
REMOVE session@, "cart", "coupon"
```

- `HASITEM%` is PHP's `isset()`: -1 if every level exists and the element is not `null`, else 0. It raises no error of its own and never calls `offsetGet` for the last level (`offsetExists` for objects). On a string it is `isset()` of a character position. `\ARRAY_KEY_EXISTS%(k, a@)` remains for keys that hold `null`.
- `REMOVE` is `unset()`: removing a missing key does nothing. The container rules are those of `ITEM(...) =`.

## Building arrays: ARRAY@, MAP@

```basic
METHOD stmt@, "execute", ARRAY@(name$, age%)
body$ = \JSON_ENCODE$(MAP@("name", name$, "tags", ARRAY@("a", "b"), "active", -1))
empty@ = ARRAY@()
```

- `ARRAY@(v1, …)` is a list with keys 0, 1, …; `MAP@(k1, v1, …)` takes key/value pairs (an odd number of arguments is a compile error). Values and keys follow the rules above. Both compile to `INIT_ARRAY` / `ADD_ARRAY_ELEMENT`; with constant arguments, the array is a compile-time literal, as PHP makes for `[1, 2, 3]`.
- QuickBASIC's true is -1, and PHP's `json_encode()` writes -1 for it. Booleans are not a PASIC type: a PHP `true` comes from `\BOOLVAL@(-1)` (a `CONST` cannot hold it, because constants are not opaque). This is a known gap, deferred (see Decisions).

## BASIC arrays and PHP arrays: TOARRAY@, FROMARRAY

```basic
DIM prices#(1 TO 3)
json$ = \JSON_ENCODE$(TOARRAY@(prices#()))      ' {"1":…,"2":…,"3":…}
FROMARRAY names$(), \EXPLODE@(",", "a,b,c")      ' REDIM names$(0 TO 2)
```

- `TOARRAY@(a())` copies a BASIC array into a PHP array, `[subscript => value]`, nested per dimension, like `PasicArray::toArray()`. Records are copied (objects of their class, as `x@ = record` makes), where `toArray()` gives the records themselves.
- `FROMARRAY a(), source@` fills the one-dimensional array `a()` (a compile error if it has more dimensions). A dynamic array (REDIM, non-constant bounds, an array parameter, or one not dimensioned yet) gets the bounds of the source's integer keys (min to max); missing keys get the default; an empty source leaves it without dimensions, as `ERASE`. A static array keeps its bounds and receives the elements in the source; a key outside them is error 9. String keys are error 9. Values convert to the element type (error 13); for records, the values must be record objects of the `TYPE` (assigned field by field). A `PasicArray` source is copied by its subscripts; any other source is error 13.

## Implementation

### Front end

- `ITEM<suffix>(…)`, `HASITEM%(…)`, `ARRAY@(…)`, `MAP@(…)`, `TOARRAY@(…)` are intrinsics with parentheses only, like `METHOD` and `NEW`, so older programs keep names such as `item$`. An array of one of these names that is dimensioned (or declared `AS type`) before keeps its meaning: `DIM item$(3)` then `item$(1)` is the array (`Lowerer::is_php_array_function`).
- `ITEM(…) = v` is an ordinary assignment target in the parser; the lowering recognizes it like `MID$(…) =`. `APPEND`, `REMOVE`, and `FROMARRAY` are statement keywords parsed as `CommandStmt`s; `REMOVE` and `FROMARRAY` become reserved words, `APPEND` already was (`OPEN … FOR APPEND`).
- The lowering is in `src/ir/lower_arrays.cpp`.

### IR

New operations, close to PHP's model but backend-neutral (`src/ir/ir.cppm`). The keys are the instruction's `args`, by value:

```
result (opaque) = ItemGet a, keys...      ; missing levels: null; error 13 if a is a string
result (bool)   = ItemHas a, keys...
ItemSet place, keys..., a                 ; key none (last) = append; error 13 unless place holds
                                          ; an array, an object, or null
ItemRemove place, keys...                 ; error 13 as for ItemSet
result (opaque) = ArrayNew key, value, …  ; key none = next index
```

The `place` of `ItemSet`/`ItemRemove` is the `@` variable or element; its subscripts are in hidden variables, because the backend reads the place for the check and then writes through it. The result of `ItemGet` converts with `FromPhp` like any PHP value. `TOARRAY@` and `FROMARRAY` are runtime functions (`ArrayToPhp`, `ArrayFromPhp`, in `src/zend/interop.cpp`).

### Zend

| IR | Opcodes |
|---|---|
| `ItemGet c, k` | `TYPE_CHECK c` (not a string, else `raise(13)`), `FETCH_DIM_IS c, k` (TMP), chained for nested keys |
| `ItemHas c, k` | `FETCH_DIM_IS` for all but the last key, `ISSET_ISEMPTY_DIM_OBJ` (isset) on the last |
| `ItemSet v, k, x` | `TYPE_CHECK v` (array, object, or null), `ASSIGN_DIM CV, k` + `OP_DATA x`; nested: `FETCH_DIM_W CV, k1` (VAR), …, `ASSIGN_DIM V, kn` + `OP_DATA` |
| `ItemSet v, (append), x` | `ASSIGN_DIM CV, UNUSED` + `OP_DATA` |
| `ItemRemove v, k` | `TYPE_CHECK v`, `UNSET_DIM CV, k`; nested: `FETCH_DIM_UNSET`, …, `UNSET_DIM` |
| `ArrayNew` | `INIT_ARRAY` + `ADD_ARRAY_ELEMENT`, or an array literal when all elements are constants |

The checks PHP does not make the PASIC way are explicit `TYPE_CHECK`s with a branch to `raise(13, …)`, as for `METHOD`. A container that is a call result goes through the hidden CV `.item`, since the check would consume a TMP; the CV is unset right after the first fetch, so the container is released as early as in PHP. For a place with a path (`rows@(i)`), the check reads the element into a TMP (`FETCH_DIM_R`), which the check releases before the write, so the write does not separate the array.

Live ranges: the `FETCH_DIM_W` chains produce VARs that live within one statement; `pass_two()` computes the live ranges of the `FETCH_DIM_IS` TMPs, so an exception from `offsetGet` in the middle of a chain frees them (tested under valgrind).

### IR interpreter

Error 73 for all of them, like the other PHP operations; `TOARRAY@`/`FROMARRAY` too, because they need PHP arrays.

## Errors

| Situation | Error |
|---|---|
| `ITEM` without a suffix, `#`/`!` key, `$` container, BASIC array value, too few arguments, `MAP@` with an odd number of arguments, `FROMARRAY` of a multi-dimensional array | compile error |
| Container a string, or a scalar target of a write | 13 |
| Value does not convert to the suffix's type | 13 |
| `FROMARRAY`: string keys, or keys outside a static array's bounds | 9 |
| `FROMARRAY`: a source that is not an array or `PasicArray`, or a value that does not convert | 13 |
| Objects without `ArrayAccess`; writes into or removals from inner levels that hold scalars | PHP's `Error` (ERR 255) or `TypeError` (ERR 13) |
| Exceptions from `ArrayAccess` methods | as for PHP calls (section 8.1) |

## Tests

- `tests/zend/php_arrays.bas`: reading flat and nested keys, missing keys at every level, conversions and their errors, `@` and numeric-string keys, writing with auto-vivification, append, copy-on-write (a copy is not changed), scalar containers, `HASITEM%` with `null` values, `REMOVE` of missing keys, an `ArrayAccess` class and `PasicArray` containers, `ARRAY@`/`MAP@` with constants and expressions, `TOARRAY@` of multi-dimensional and record arrays, `FROMARRAY` into dynamic, static, fixed-length string, and record arrays.
- `tests/ir/php_arrays.bas` (the IR) and `tests/ir/err_arrays.bas` (compile errors).
- `examples/addressbook.bas` reads a `FETCH_ASSOC` row with `ITEM` and passes `ARRAY@(…)` to `execute()`.
- Run with the JIT off, tracing and function JIT, and the full opcache optimizer: same output. Valgrind: no errors or leaks, also for exceptions thrown by `ArrayAccess` methods in the middle of a chain.

## Decisions

The open questions of the design, as decided:

1. Missing keys give `null`/empty (no strict mode, no `DEFAULT` clause), like the superglobal helpers. `HASITEM%` tells missing from empty.
2. Appending is the statement `APPEND a@ [, key …], value`, not `ITEM(a@,) = v`.
3. Booleans for PHP are deferred: `@` conversions of -1/0 stay integers, `\BOOLVAL@(-1)` gives `true`. To be decided together with named arguments for `METHOD`.
