# FOREACH

Status: implemented (Zend backend and IR interpreter; PHP sources need the Zend backend). Relates to DESIGN.md sections 8.1 (conversions), 9 (`@` values), 12 (BASIC arrays), 12.1 (`PasicArray`), and 14.1 (loops).

## Motivation

PHP data reaches PASIC as opaque `@` values: query results, decoded JSON, `explode()` output, iterators. PASIC can store and pass them along, but it cannot look inside them. Today the only way is a PHP wrapper per use (`\COUNT%`, then `\MY_GET$(a@, i%)`), which does not work for string keys or iterators. BASIC arrays also lack a loop that takes the bounds from the array itself.

`FOREACH` walks two kinds of source with the same statement: BASIC arrays declared with `DIM` (or `REDIM`), and PHP values held in `@` variables (arrays and `Traversable` objects). It hands each key and value to ordinary typed BASIC variables, so the loop body stays fully typed.

## Syntax

```
FOREACH [key-variable, ...,] value-variable IN source
    statements
NEXT [value-variable]
```

- `source` is either:
  - a BASIC array declared with `DIM`/`REDIM`, written `name()` as when passing a whole array to a `SUB`. The parentheses are needed because, as in QuickBASIC, `a` and `a()` are different variables: `FOREACH v IN a` would name the scalar `a`;
  - or an `@` expression (a variable, `\FUNC@(...)`, `GET@("x")`, ...).
- With one variable it receives the value. With more variables the last one receives the value and the ones before it receive the key. PHP sources have one key; a BASIC array with *n* dimensions has *n* subscripts. This is PHP's order (`foreach ($a as $k => $v)`), and a single variable still means "the values".
- The variables are ordinary variables, array elements, or record fields. Their types come from suffixes, `DEFtype`, or `DIM … AS`, as everywhere else. That is how the user chooses the conversion.
- `NEXT` ends the loop, and `EXIT FOR` leaves it, as for `FOR` loops. A variable after `NEXT` must be the value variable.
- `FOR EACH` (two words, as in Visual Basic) is accepted as a synonym.

Examples:

```basic
' Values only
FOREACH word$ IN \EXPLODE@(" ", "the quick brown fox")
    PRINT UCASE$(word$)
NEXT

' Key and value, each with its own type
scores@ = \JSON_DECODE@("{""ann"": 12, ""bob"": 7}", -1)
FOREACH name$, points% IN scores@
    PRINT name$; points%
NEXT

' Keep a nested value opaque and walk it in turn
FOREACH id%, row@ IN \FETCH_ROWS@(db@)
    FOREACH column$, cell$ IN row@
        PRINT id%; column$; "="; cell$
    NEXT
NEXT

' Iterators and generators
FOREACH line$ IN \READ_LINES@("data.txt")   ' a PHP generator function (yield)
    IF line$ = "" THEN EXIT FOR
    PRINT line$
NEXT

' BASIC arrays declared with DIM
DIM names$(1 TO 3)
names$(1) = "Ann": names$(2) = "Bob": names$(3) = "Cy"
FOREACH n$ IN names$()
    PRINT n$
NEXT
FOREACH i%, n$ IN names$()   ' i% = 1, 2, 3: the subscript
    PRINT i%; n$
NEXT

TYPE Account
    owner AS STRING * 20
    balance AS DOUBLE
END TYPE
DIM accounts(10) AS Account
DIM acc AS Account
FOREACH acc IN accounts()
    total# = total# + acc.balance
NEXT

' Several dimensions: one key variable per subscript
DIM grid#(1 TO 3, 0 TO 4)
FOREACH row%, col%, cell# IN grid#()
    IF cell# > 0 THEN PRINT row%; col%; cell#
NEXT
FOREACH v# IN grid#()        ' row-major order, values only
    total# = total# + v#
NEXT
```

## Semantics

### Common rules

- Each step converts the key and the value to their variables' types by the PHP result rules (DESIGN.md section 8.1): `null` gives 0 or `""`, booleans -1 and 0, numeric strings convert to numbers, a double converts to an integer only when it is integral, and arrays and objects convert only to `@`. A failed conversion raises error 13 in the `FOREACH` statement. Under `ON ERROR`, storing one element is a statement of its own: `RESUME NEXT` continues with the next element, `RESUME` retries the conversion. An error from the iterator itself (a generator throwing) resumes after the whole loop.
- An `@` value variable receives the element as is: nested arrays and objects stay usable.
- A fixed-length string variable is padded or truncated as on assignment. A record variable can receive elements of a record array of the same `TYPE`. A record from PHP is a type mismatch, because PHP values have no PASIC record type.
- After the loop the variables keep the last values assigned. If there are no elements, the body does not run and the variables are unchanged.
- The source expression is evaluated once, before the first step.
- `GOTO` out of the loop and `EXIT FOR` are allowed; `GOTO` into the body is not (the same check as for `FOR`). `RETURN` from a `GOSUB` inside the body behaves as in `FOR` loops. For PHP sources, every way out of the loop frees the iterator at once (see Implementation).

### PHP sources (`@`)

| Source value | Iteration |
|---|---|
| PHP array | Its elements in order. The loop walks a snapshot, like PHP's by-value `foreach`: changes to the variable that held the array do not affect the loop. |
| `Traversable` object (`Iterator`, `IteratorAggregate`, generators, `PasicArray`) | PHP's iterator protocol, including `getIterator()`. Keys can be any type; they convert like values. |
| Other object | Error 13. PHP would walk the public properties, but PASIC does not expose the object model (section 10). |
| `null`, scalars, resources | Error 13 (`Type mismatch: … cannot be iterated`). |

Exceptions thrown by an iterator propagate like exceptions from PHP calls (section 8.1), and are trapped by `ON ERROR` in the same way.

### BASIC arrays (`DIM`, `REDIM`)

Every kind of BASIC array works:

- static arrays (`DIM a(10)`, `DIM a(1 TO 3, 1 TO 3)`), dynamic arrays (`REDIM`, or `DIM` with variable bounds), and implicit arrays (used without `DIM`, bounds 0 to 10);
- any element type: numbers, strings, fixed-length strings (`DIM s(5) AS STRING * 8`), records (`DIM a(10) AS Account`, with a record variable of the same `TYPE` as the value variable), and `@` arrays (`DIM rows@(5)`, the value variable `@`);
- `DIM SHARED` arrays, arrays listed with `SHARED` in a procedure, `STATIC` arrays, and array parameters (`SUB Total(a#())`; their dimensions are only known at run time);
- `OPTION BASE` and explicit `lower TO upper` bounds: the keys are the actual subscripts, not positions.

An array that `ERASE` freed has no elements, so the body does not run.

- The elements are visited in row-major order (the last subscript changes fastest), the order of the storage and of `PasicArray::toArray()`.
- The loop walks a snapshot of the array taken at the start (copy on write, so taking it costs nothing until the array changes). Assignments to elements, `REDIM`, and `ERASE` inside the body do not change what the loop visits; they take effect for the next `FOREACH`. This is the same rule as for PHP arrays and as PHP's by-value `foreach`.
- Key variables must be numeric. With key variables there must be either none or exactly one per dimension; a mismatch is a compile error when the number of dimensions is known (it is not known for array parameters), and error 9 otherwise.
- The value variable receives a copy. To change elements, assign through the subscripts: `grid#(row%, col%) = 0`.

### By-reference iteration (later)

PHP's `foreach ($a as &$v)` has no counterpart. If it is needed, `FOREACH BYREF v# IN a#()` could write the value variable back after each step: through `PasicArray` for BASIC arrays, or as a reference for `@` arrays. This is left out of the first version, because writing back interacts with snapshots and conversions in ways that need their own rules.

## Implementation

### Front end

- Parser (`parse_foreach` in `src/parser/core_statements.cpp`): `FOREACH` is a block statement in the statement registry, with `NEXT` as its terminator; `FOR EACH` is recognized in `parse_for` (unless `EACH` is a counter, `FOR each = …`). `NEXT` may name the value variable, and `NEXT j, v` closes nested loops as for `FOR`. AST: `ForEachStmt { ExprList targets; ExprPtr source; StmtList body; }`. `IN` is not a reserved word.
- Lowering (`Lowerer::foreach` in `src/ir/lower.cpp`) decides the kind of source: `name()` naming an array is a BASIC array; an expression of type `Opaque` is a PHP source; anything else is a compile error. Targets are ordinary lvalues and are stored through the usual assignment code (`Lowerer::store`), so conversions, fixed-length padding, and record copies behave as in `LET`.

### BASIC arrays: plain IR

```
.fe_array = arr                      ' snapshot (hidden variable)
.fe_count = ArrayCount(.fe_array, keys)   ' elements; keys > 0 checked against the dimensions (error 9)
.fe_key = 1
L_top:
  if .fe_key > .fe_count goto L_end
  key_d = ArraySubscript(.fe_array, .fe_key, d)  ' per key variable
  value = load .fe_array[.fe_key]    ' storage key = 1 + row-major offset
  body
L_next:
  .fe_key = .fe_key + 1
  goto L_top
L_end:
  .fe_array = null
```

The walk is linear over the storage, so it works for any number of dimensions, also for array parameters whose dimensions are only known at run time. `ArrayCount` and `ArraySubscript` exist in both hosts; the interpreter runs this form fully.

### PHP sources: IR

The lowering emits three backend-neutral operations; the iterator is a hidden variable of type `Opaque`, which a backend may use or not:

```
IterBegin .fe_iter = source, L_end   ' error 13 unless an array or a Traversable object
L_top:
  IterFetch .fe_value, .fe_key = .fe_iter, L_end   ' next element, or jump at the end
  key   = .fe_key                    ' converted by the store
  value = .fe_value
  body
L_next:
  goto L_top
L_end:
  IterEnd .fe_iter                   ' releases the iterator
```

Every jump out of the loop releases the iterators it leaves: `EXIT FOR`, `EXIT DO`, `EXIT SUB`/`FUNCTION`, `GOTO` and `ON … GOTO` to a label outside (also back to before the loop, which restarts it). For these the lowering emits `IterEnd .fe_iter, 1` (an early release) on the jump's path; for `ON … GOTO`, which is one `Switch`, through a small trampoline per case. `GOTO` or `GOSUB` into the body of a `FOREACH` over a PHP value is a compile error, because the iterator would not exist there.

### Zend: PHP's own opcodes

| IR | Opcodes |
|---|---|
| `IterBegin` | `iter_check(source)` (error 13, see above), then `FE_RESET_R` into a loop `VAR`, jumping to `L_end` for an empty source |
| `IterFetch` | `FE_FETCH_R` of the loop `VAR` straight into the value's CV, the key as its result `TMP`, jumping to `L_end` at the end |
| `IterEnd` | `FE_FREE` of the loop `VAR`; an early release is marked `ZEND_FREE_ON_RETURN`, so it does not end the `VAR`'s live range |

`pass_two` computes the loop's live range, so an exception inside the loop frees the iterator as for a PHP `foreach`. This is the same code PHP compiles for `foreach ($a as $k => $v)`, and the optimizer and the JIT treat it as such (array loops are compiled to direct hash walks).

Two cases keep the iterator in its variable instead, as a `PASIC\Runtime\Iteration` object (`iter_open`, `iter_next`, `iter_key`, `iter_value`, a snapshot of an array with a hash position, or the object's `zend_object_iterator`, rewound):

- Functions (and the module code) with `ON ERROR`: when an error is caught, PHP frees the live loop `VAR`s before the handler runs, and `RESUME` would continue the loop with a freed iterator. The variable survives the catch.
- Functions with a `GOSUB` inside a `FOREACH` over a PHP value: `RETURN` jumps back through PHP's return dispatch (a `SWITCH` on the return address), so there are paths into the loop on which the loop `VAR` is not defined. Opcache's SSA construction cannot handle that (it crashes). Moving the subroutine body into a `SUB` avoids the fallback.

The fallback costs three internal calls per element; both forms give the same results.

Known limitation: a `GOSUB` subroutine that is outside the loop and leaves it with `GOTO` (not `RETURN`) skips the release of the loop's iterator; the iterator is then freed with the frame, at the end of the function or program.

### IR interpreter

The array form runs natively. For PHP sources, `IterOpen` raises error 73 like the other interop functions.

## Errors

| Situation | Error |
|---|---|
| Source is neither `@` nor `name()` | compile error |
| Key variables given, but neither none nor one per dimension (dimensions known) | compile error |
| String key variable for a BASIC array | compile error (type mismatch) |
| `@` source that is not an array or `Traversable` | 13 |
| Key or value does not convert | 13 |
| Wrong number of key variables for an array parameter | 9 |

## Tests

- `tests/zend/foreach_php.bas`: arrays (list, associative, nested via `@`), `ArrayIterator`, a generator, an `IteratorAggregate`, key and value conversions including error 13 under `ON ERROR`/`RESUME NEXT`, `EXIT FOR`, the snapshot rule, an empty array, a non-iterable value, and a generator that throws.
- `tests/zend/foreach_arrays.bas`, also run by the interpreter (`interp/foreach_arrays`): 1-D and 2-D arrays with explicit bounds, `OPTION BASE`, fixed-length strings, records, element and field targets, the snapshot rule, nested loops, `EXIT FOR`, `GOTO` out, implicit, dynamic, and erased arrays, array parameters, and the run-time key check.
- `examples/addressbook.bas`: `PDOStatement` and `fetchAll()` results.
- Checked with the tracing JIT and valgrind.

## Open questions

1. Is `NEXT` the right terminator, or does a distinct `END FOREACH` read better for nested mixed loops? `NEXT` keeps `EXIT FOR` natural and matches Visual Basic.
2. Should plain objects iterate their public properties, as in PHP? Currently they do not (error 13), to keep section 10's rule that PASIC does not see the object model.
3. Should `null` iterate zero times instead of raising error 13? That is convenient for optional data, but hides mistakes. A `GET@`-style default (`FOREACH v$ IN rows@, \EMPTY@`) is not proposed.
