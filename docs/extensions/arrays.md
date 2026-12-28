# PHP arrays: ITEM, APPEND, ARRAY@

Most PHP data is arrays: decoded JSON, database rows, configuration, the results of `explode()` and `preg_match()`. A PHP array is held in an [`@` value](opaque-values.md), and these functions and statements read and change it:

```basic
row@ = \JSON_DECODE@(json$, -1)          ' {"city": "Berlin", "tags": ["a", "b"]}
PRINT ITEM$(row@, "city")               ' Berlin
PRINT ITEM$(row@, "tags", 0)            ' a: $row["tags"][0]
IF HASITEM%(row@, "zip") THEN PRINT ITEM$(row@, "zip")

ITEM(row@, "zip") = "10115"             ' $row["zip"] = "10115"
APPEND row@, "tags", "c"                ' $row["tags"][] = "c"
REMOVE row@, "city"                     ' unset($row["city"])

PRINT \JSON_ENCODE$(MAP@("name", n$, "tags", ARRAY@("a", "b")))
```

| Form | Meaning | PHP |
|---|---|---|
| `ITEM<suffix>(container@, key [, key …])` | An element; more keys walk into nested arrays | `$c[k1][k2] ?? null` |
| `ITEM(container@, key [, key …]) = value` | Stores an element, creating the missing levels | `$c[k1][k2] = value` |
| `APPEND container@ [, key …], value` | Appends to a list | `$c[k1][] = value` |
| `HASITEM%(container@, key [, key …])` | -1 if the element exists and is not `null`, else 0 | `isset($c[k1][k2])` |
| `REMOVE container@, key [, key …]` | Removes an element | `unset($c[k1][k2])` |
| `ARRAY@(v1, v2, …)` | A new list (keys 0, 1, …) | `[v1, v2, …]` |
| `MAP@(k1, v1, k2, v2, …)` | A new array from key/value pairs | `[k1 => v1, k2 => v2, …]` |
| `TOARRAY@(a())` | A copy of a BASIC array as a PHP array | |
| `FROMARRAY a(), source@` | Fills a BASIC array from a PHP array | |

The other array functions are PHP's: `\COUNT%(a@)`, `\ARRAY_KEYS@(a@)`, `\IN_ARRAY%(x, a@)`, `\SORT(a@)`, and so on. [`FOREACH`](foreach.md) walks a PHP array's elements.

All of these compile to PHP's own array operations, so they are as fast as the same PHP code, also with opcache and the JIT.

## Keys

- A key is a string or an integer, as in PHP: `ITEM$(row@, "name")`, `ITEM$(list@, i%)`. A numeric string such as `"5"` is the integer key 5, as always in PHP.
- An `@` value can be a key too, for example a key from `FOREACH`.
- A `#` or `!` value is a compile error, because PHP would cut it off with a deprecation notice. Use `CINT`: `ITEM$(list@, CINT(x#))`.

## Reading: ITEM

```
value = ITEM<suffix>(container@, key [, key …])
```

- The suffix is the type of the result, and it is required: `ITEM$`, `ITEM%`, `ITEM&`, `ITEM!`, `ITEM#`, or `ITEM@`. The element converts by the [result rules](php-functions.md#results) of PHP calls: `null` gives 0 or `""`, numeric strings convert to numbers, and arrays and objects only go into `ITEM@`. Anything else is error 13.
- **A missing key gives `null`**, so 0 or `""`, with no warning. A missing level of nested keys gives `null` too, not an error. To tell a missing key from an empty value, use `HASITEM%`, or `\IS_NULL%(ITEM@(…))`.
- The container is any `@` expression, also a PHP call: `ITEM$(\PARSE_URL@(url$), "host")`.
- Containers are PHP arrays and objects that implement `ArrayAccess`, such as `ArrayObject`, [`PasicArray`](calling-from-php.md), and the collections of PHP frameworks. For objects, `ITEM` calls `offsetExists` and `offsetGet`, as PHP's `??` does.
- A string is not a container: `ITEM$(s@, 1)` is error 13 when `s@` holds a string, and a compile error when the container is a `$` value. (PHP would give the character at that position.) Other values, such as `null` or a number, give `null`.

## Writing: ITEM(…) =, APPEND

```
ITEM[suffix](container@, key [, key …]) = value
APPEND container@ [, key …], value
```

- The container must be an `@` variable or an element of an `@` array (`rows@(i)`): the write changes it, like any assignment.
- **Missing levels become arrays**: `ITEM(cfg@, "db", "host") = "localhost"` creates `cfg@["db"]` if it does not exist. A variable that holds `null` (an `@` variable that was never assigned, for example) becomes an array on the first write.
- **Copies stay separate.** After `b@ = a@`, writing into `b@` does not change `a@`, because PHP arrays are values, like PASIC's own arrays. (PHP copies an array when it is first changed, not when it is assigned.)
- The value is stored as its PHP value: integers, doubles, and strings as such, and `@` values as they are. A fixed-length string keeps its padding, and a record is stored as a copy of its [object](records.md). A BASIC array cannot be stored: use `TOARRAY@(a())`. With a suffix (`ITEM%(…) = 2.6`), the value is converted to that type first.
- `APPEND` adds the value at the next integer key of the array that the keys lead to: `APPEND l@, x` is `$l[] = x`, and `APPEND cfg@, "hosts", h$` is `$cfg["hosts"][] = h$`.
- Writing into a container that holds a string or a number is error 13. PHP would change a string's characters, and raises an `Error` for numbers.
- `ArrayAccess` objects receive `offsetSet` (with `null` as the key for `APPEND`). A write through nested keys on an object needs an `offsetGet` that returns by reference, as in PHP; otherwise PHP's notice "Indirect modification" applies.

## HASITEM% and REMOVE

```
present = HASITEM%(container@, key [, key …])
REMOVE container@, key [, key …]
```

- `HASITEM%` is PHP's `isset()`: -1 if every level exists and the element is not `null`, else 0. A key that holds `null` counts as missing; `\ARRAY_KEY_EXISTS%(key, a@)` tells the two apart. `HASITEM%` raises no error of its own, whatever the container; for objects it calls `offsetExists`, whose exceptions propagate. On a string it tests a character position, as `isset()` does.
- `REMOVE` is PHP's `unset()`. Removing a key that does not exist does nothing, also when a level before it is missing. The container rules are those of `ITEM(…) =`. Removing an element of a list does not renumber the rest: use `\ARRAY_VALUES@(l@)` for that.

## Building arrays: ARRAY@ and MAP@

```basic
METHOD stmt@, "execute", ARRAY@(name$, age%)
body$ = \JSON_ENCODE$(MAP@("name", name$, "tags", ARRAY@("a", "b")))
empty@ = ARRAY@()
```

- `ARRAY@(v1, …)` is a list with the keys 0, 1, …, and `MAP@(k1, v1, …)` takes keys and values in pairs. An odd number of arguments to `MAP@` is a compile error. Keys and values follow the rules above.
- When every argument is a constant, the array is built when the program is compiled, as PHP does for `[1, 2, 3]`.
- PASIC has no Boolean type: true is -1, and that is what PHP receives, so `json_encode()` writes `-1`. For a PHP `true`, use `\BOOLVAL@(-1)`.

## BASIC arrays and PHP arrays: TOARRAY@, FROMARRAY

```basic
DIM prices#(1 TO 3)
json$ = \JSON_ENCODE$(TOARRAY@(prices#()))      ' {"1":0,"2":0,"3":0}
FROMARRAY names$(), \EXPLODE@(",", "a,b,c")      ' names$(0 TO 2)
```

- `TOARRAY@(a())` copies a BASIC array into a new PHP array. The subscripts are the keys, and a multi-dimensional array becomes nested arrays, one level per dimension. Records are copied. Changing the copy does not change `a()`, and the other way round. To give PHP access to the array itself instead of a copy, pass `a()` to a PHP function, which receives a [`PasicArray`](calling-from-php.md).
- `FROMARRAY a(), source@` fills the one-dimensional array `a()` from a PHP array, whose integer keys are the subscripts. Values convert to the array's type as in `ITEM`; for an array of records, the values must be records of that `TYPE`.
  - A **dynamic** array (`REDIM`, an array not dimensioned yet, or an array parameter) gets the bounds of the keys, from the smallest to the largest. Missing keys in between get the default value (0, `""`). An empty source leaves the array without elements, as `ERASE` does.
  - A **static** array (`DIM` with constant bounds) keeps its bounds. The elements in the source replace those with the same subscripts, and the others keep their values. A key outside the bounds is error 9.
  - A string key is error 9, and a source that is not an array or a `PasicArray` is error 13.

## Names

`ITEM`, `HASITEM`, `ARRAY`, `MAP`, and `TOARRAY` are functions only when followed by parentheses, and only when no array of that name is dimensioned, so existing programs with an array `item$()` keep working. `APPEND` (already reserved by `OPEN`), `REMOVE`, and `FROMARRAY` start statements and are reserved.

The `pasic --run` interpreter compiles these, but raises error 73 when one of them runs.
