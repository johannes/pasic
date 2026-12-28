# PHP array access

Status: design, not implemented. Relates to DESIGN.md sections 8.1 (conversions), 9 (`@` values), 12 (BASIC arrays), 12.1 (`PasicArray`), docs/FOREACH.md, and docs/METHOD.md.

## Motivation

PHP data is mostly arrays: decoded JSON, database rows, configuration, `$_GET`-style maps, results of `explode()` and `preg_match()`. PASIC can hold them in `@` values and walk them with `FOREACH`, but it cannot:

- read one element by key: `row["city"]` needs a loop over all columns (examples/addressbook.bas);
- change an element, append to a list, or remove a key;
- build an array to pass to PHP: `PDOStatement::execute([$a, $b])`, `json_encode()`, `http_build_query()` need PHP helper functions today;
- test whether a key exists without a `\ARRAY_KEY_EXISTS%` call.

This design adds a small set of intrinsics with QuickBASIC's usual shape: a typed function to read, a statement form to write, like `MID$` and `MID$(…) =`. They compile to PHP's own array opcodes, so they are as fast as PHP code and work on `ArrayAccess` objects too.

## Summary

| Form | Meaning | PHP |
|---|---|---|
| `ITEM<suffix>(container@, key [, key …])` | Read an element; nested keys walk into nested arrays | `$c[k1][k2] ?? null`, converted |
| `ITEM(container@, key [, key …]) = value` | Write an element, creating nested arrays as needed | `$c[k1][k2] = value` |
| `ITEM(container@, key …,) = value` | Append (empty last key) | `$c[k1][] = value` |
| `HASITEM%(container@, key [, key …])` | -1 if the element exists and is not `null` | `isset($c[k1][k2])` |
| `REMOVE container@, key [, key …]` | Remove an element | `unset($c[k1][k2])` |
| `ARRAY@()`, `ARRAY@(v1, v2, …)` | A new list | `[v1, v2, …]` |
| `MAP@(k1, v1, k2, v2, …)` | A new map from key/value pairs | `[k1 => v1, k2 => v2, …]` |
| `TOARRAY@(a())` | A BASIC array as a PHP array (a copy) | `PasicArray::toArray()` |
| `FROMARRAY a(), list@` | Fill a BASIC array from a PHP list or map (`REDIM` to fit) | — |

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
- **Keys** are strings or integers, as in PHP. A `$` expression is a string key and a `%`/`&` expression an integer key; PHP turns numeric strings such as `"5"` into integer keys, as always. A `#`/`!` key is a compile error (PHP would truncate it with a deprecation notice): use `CINT`.
- **Containers**: PHP arrays, and objects that implement `ArrayAccess` (`ArrayObject`, `PasicArray`, framework collections), whose `offsetGet` is called. Strings are not containers (PHP's string offsets): `ITEM$("abc", 1)` is a compile error for a `$` operand, and error 13 for a string held in `@`. Other values (`null`, numbers) give `null` for reading, as in PHP.
- The container is any `@` expression, also a call: `ITEM$(\PARSE_URL@(u$), "host")`.

## Writing: ITEM(...) =

```basic
ITEM(config@, "db", "host") = "localhost"   ' creates $config["db"] if missing
ITEM(config@, "db", "port") = 5432
ITEM(list@,) = "appended"                    ' $list[] = ...
ITEM(matrix@, i%, j%) = x#
```

- The container must be an `@` variable (or an `@` array element `rows@(i)`), not an expression: like any assignment, the write changes that variable. PHP's copy-on-write applies: an array that was copied from another variable is separated on the first write, so writes never change a copy elsewhere. That is the same value semantics as PASIC's own arrays.
- The value is stored as its PHP value: integers, doubles, and strings as such, `@` values as is. A fixed-length string is stored with its padding. Records cannot be stored (error at compile time), and nor can BASIC arrays: use `TOARRAY@(a())` or pass `a()` to make a `PasicArray`.
- A variable that holds `null` becomes an array on the first write, as in PHP (`$x[] = 1` on `null`). Writing into a scalar (number, string) is error 13, unlike PHP, which raises an `Error` for strings and warns for numbers.
- An empty last key appends: `ITEM(a@,) = v`. `ITEM(a@, , "x") = v` (an empty key in the middle) is a compile error.
- `ArrayAccess` objects receive `offsetSet`; writes through nested keys on objects work only if `offsetGet` returns by reference, as in PHP (otherwise PHP's notice "Indirect modification" applies; PASIC reports it as error 5).

## Testing and removing: HASITEM%, REMOVE

```basic
IF HASITEM%(row@, "email") THEN PRINT ITEM$(row@, "email")
REMOVE session@, "cart", "coupon"
```

- `HASITEM%` is PHP's `isset()`: -1 if every level exists and the element is not `null`, else 0. It never raises an error and never calls `offsetGet` for the last level (`offsetExists` for objects). `\ARRAY_KEY_EXISTS%(k, a@)` remains for keys that hold `null`.
- `REMOVE` is `unset()`: removing a missing key does nothing. The container rules are those of `ITEM(...) =`.

## Building arrays: ARRAY@, MAP@

```basic
METHOD stmt@, "execute", ARRAY@(name$, age%)
body$ = \JSON_ENCODE$(MAP@("name", name$, "tags", ARRAY@("a", "b"), "active", -1))
empty@ = ARRAY@()
```

- `ARRAY@(v1, …)` is a list with keys 0, 1, …; `MAP@(k1, v1, …)` takes key/value pairs (an odd number of arguments is a compile error). Values and keys follow the rules above. Both compile to `INIT_ARRAY` / `ADD_ARRAY_ELEMENT`; with constant arguments, the array is a compile-time literal (an immutable array, as PHP makes for `[1, 2, 3]`).
- QuickBASIC's true is -1, and PHP's `json_encode()` writes -1 for it. Booleans are not a PASIC type: a PHP `true` comes from `\BOOLVAL@(-1)` (a `CONST` cannot hold it, because constants are not opaque). This is a known gap, not addressed here (open question 3).

## BASIC arrays and PHP arrays: TOARRAY@, FROMARRAY

```basic
DIM prices#(1 TO 3)
json$ = \JSON_ENCODE$(TOARRAY@(prices#()))      ' {"1":…,"2":…,"3":…}
FROMARRAY names$(), \EXPLODE@(",", "a,b,c")      ' REDIM names$(0 TO 2)
```

- `TOARRAY@(a())` copies a BASIC array into a PHP array, `[subscript => value]`, nested per dimension: the same as `PasicArray::toArray()`. Records become maps of their fields (upper-case names).
- `FROMARRAY a(), source@` makes the dynamic array `a()` one-dimensional with the bounds of the source's integer keys (min to max; error 9 for string keys, and for gaps when the array element type has no "missing" value: gaps get the default), converting the values to the element type. Static arrays keep their bounds and receive the elements that fit (others are error 9). `FROMARRAY` with a `PasicArray` source copies element by element.

## Implementation

### Front end

- `ITEM<suffix>(…)`, `HASITEM%(…)`, `ARRAY@(…)`, `MAP@(…)`, `TOARRAY@(…)` are intrinsics (with parentheses only, like `METHOD` and `NEW`, so older programs keep names such as `item$`). `ITEM(…) = v` is a new assignment target, parsed like `MID$(…) =`; `REMOVE` and `FROMARRAY` are statements.
- An empty argument in a call (`ITEM(a@,)`) is new syntax: the argument list parser records it as a null `ExprPtr`, which every other construct rejects.

### IR

New operations, close to PHP's model but backend-neutral:

```
result (opaque) = ItemGet container, keys...       ; missing levels: null
ItemSet place, keys..., value                     ; place: the @ variable or element; key none = append
result (int)    = ItemHas container, keys...
ItemRemove place, keys...
result (opaque) = ArrayNew (keys and values...)    ; key none = next index
```

The result of `ItemGet` converts with `FromPhp` like any PHP value. `TOARRAY@` and `FROMARRAY` are runtime functions (`ArrayToPhp`, `ArrayFromPhp`); they use the existing array helpers.

### Zend

| IR | Opcodes |
|---|---|
| `ItemGet c, k` | `FETCH_DIM_IS c, k` (TMP), chained for nested keys: `FETCH_DIM_IS T, k2` |
| `ItemSet v, k, x` | `ASSIGN_DIM CV, k` + `OP_DATA x`; nested: `FETCH_DIM_W CV, k1` (VAR), …, `ASSIGN_DIM V, kn` + `OP_DATA` |
| `ItemSet v, (append), x` | `ASSIGN_DIM CV, UNUSED` + `OP_DATA` |
| `ItemHas c, k` | `ISSET_ISEMPTY_DIM_OBJ` (isset) on the last level, `FETCH_DIM_IS` before it |
| `ItemRemove v, k` | `UNSET_DIM CV, k`; nested: `FETCH_DIM_UNSET`, …, `UNSET_DIM` |
| `ArrayNew` | `INIT_ARRAY` + `ADD_ARRAY_ELEMENT`, or an array literal when all elements are constants |

The checks PHP does not do the PASIC way are explicit, as for `METHOD`: a string container (`TYPE_CHECK` on the operand, error 13), a scalar target of a write. Places that are `@` array elements (`rows@(i)`) use `FETCH_DIM_W` on the PASIC array's storage key first, which the backend already does for `Store`.

Live ranges: `FETCH_DIM_W` chains produce VARs that PHP uses within one statement only, so the rules that made FOREACH special (docs/FOREACH.md) do not apply.

### IR interpreter

Error 73 for all of them, like the other PHP operations. `TOARRAY@`/`FROMARRAY` need PHP arrays too.

## Errors

| Situation | Error |
|---|---|
| `ITEM` without a suffix, `#`/`!` key, string (`$`) container, record value, empty key not last, `MAP@` with an odd number of arguments | compile error |
| Container a string, or a scalar target of a write | 13 |
| Value does not convert to the suffix's type | 13 |
| `ArrayAccess` `offsetGet` not by reference for a nested write | 5 |
| `FROMARRAY`: string keys, or elements outside a static array's bounds | 9 |
| Exceptions from `ArrayAccess` methods | as for PHP calls (section 8.1) |

## Tests

- Golden `zend` tests: reading flat and nested keys, missing keys at every level, conversions and their errors, writing with auto-vivification, append, copy-on-write (a copy is not changed), `HASITEM%` with `null` values, `REMOVE` of missing keys, `ArrayObject` and `PasicArray` containers, `ARRAY@`/`MAP@` with constants and expressions, `TOARRAY@` of multi-dimensional and record arrays, `FROMARRAY` into dynamic and static arrays.
- `examples/addressbook.bas` rewritten with `ITEM$(row@, "name")` and `ARRAY@(…)` for `execute()`.
- JIT and opcache optimizer runs (the `FETCH_DIM_*` chains), valgrind.

## Open questions

1. Should missing keys be an error instead (strict), with a separate `ITEM$(…, DEFAULT x)`? The proposal follows the superglobal helpers: missing means empty.
2. Is `ITEM(a@,) = v` readable enough for append, or should it be a statement `APPEND a@, v`?
3. Booleans for PHP (`true`/`false` in `ARRAY@`, JSON): a `TRUE@`/`FALSE@` pair of intrinsics, or a rule that `@` conversions of -1/0 stay integers (current) — worth deciding together with named arguments for `METHOD`.
