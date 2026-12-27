# Proposal: FOREACH

Status: proposal, not implemented. Relates to DESIGN.md sections 8.1 (conversions), 9 (`@` values), 12 (BASIC arrays), 12.1 (`PasicArray`), and 14.1 (loops).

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

- Each step converts the key and the value to their variables' types by the PHP result rules (DESIGN.md section 8.1): `null` gives 0 or `""`, booleans -1 and 0, numeric strings convert to numbers, a double converts to an integer only when it is integral, and arrays and objects convert only to `@`. A failed conversion raises error 13 in the `FOREACH` statement. `ERL` and `RESUME` treat it like the loop's own line, so `RESUME NEXT` skips to the next element.
- An `@` value variable receives the element as is: nested arrays and objects stay usable.
- A fixed-length string variable is padded or truncated as on assignment. A record variable can receive elements of a record array of the same `TYPE`. A record from PHP is a type mismatch, because PHP values have no PASIC record type.
- After the loop the variables keep the last values assigned. If there are no elements, the body does not run and the variables are unchanged.
- The source expression is evaluated once, before the first step.
- `GOTO` out of the loop and `EXIT FOR` are allowed; `GOTO` into the body is not (the same check as for `FOR`). `RETURN` from a `GOSUB` inside the body behaves as in `FOR` loops.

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
- The bounds are read once, at the start (`LBOUND`/`UBOUND` of every dimension). A `REDIM` or `ERASE` of the array inside the body takes effect for the next `FOREACH`; the running loop raises error 9 when it reads an element that no longer exists.
- Key variables must be numeric. With key variables there must be either none or exactly one per dimension; a mismatch is a compile error when the number of dimensions is known (it is not known for array parameters), and error 9 otherwise.
- The value variable receives a copy. To change elements, assign through the subscripts: `grid#(row%, col%) = 0`.

### By-reference iteration (later)

PHP's `foreach ($a as &$v)` has no counterpart in this proposal. If it is needed, `FOREACH BYREF v# IN a#()` could write the value variable back after each step: through `PasicArray` for BASIC arrays, or as a reference for `@` arrays. This is left out of the first version, because writing back interacts with snapshots and conversions in ways that need their own rules.

## Implementation

### Front end

- Parser: `FOREACH` (and `FOR EACH`) is a block statement registered in the statement registry, with `NEXT` as its terminator. AST: `ForEachStmt { std::vector<ExprPtr> targets; ExprPtr source; StmtList body; }`.
- Lowering decides the kind of source from its type: `name()` with a known array is a BASIC array; an expression of type `Opaque` is a PHP source; anything else is a compile error (`FOREACH needs an @ value or an array written name()`).

### BASIC arrays: plain IR

These need no new IR: lowering expands the loop into nested counting loops, like `FOR` loops with `LBOUND`/`UBOUND` limits kept in hidden variables. The innermost loop body loads the element with `Index` + `Load` and stores it into the value variable. Both backends run this natively, and the interpreter supports it at once.

### PHP sources: iterator runtime functions (phase 1)

New runtime functions keep the IR backend-neutral:

| Function | Meaning |
|---|---|
| `IterOpen(source) -> @` | Validates the source (error 13), and returns an iterator: an `ArrayIterator` over a snapshot of an array, the result of `getIterator()` (repeated until an `Iterator` comes back), or the `Iterator` itself. It also rewinds the iterator. |
| `IterValid(it) -> i` | -1 while there is a current element |
| `IterKey(it) -> @`, `IterValue(it) -> @` | The current key and value, converted with the existing `FromPhp` |
| `IterNext(it)` | Advances |

Lowering:

```
it@ = IterOpen(source)              ' hidden variable of type Opaque
L_top:
  JumpIfFalse IterValid(it@), L_end
  key   = FromPhp(IterKey(it@), kind)
  value = FromPhp(IterValue(it@), kind)
  body
L_continue:
  IterNext(it@)
  Jump L_top
L_end:
  it@ = null                        ' releases the iterator early
```

The iterator lives in a hidden compiled variable, not a temporary, so `GOTO` out of the loop, `EXIT FOR`, errors, and `RESUME` need no special cleanup: the variable is freed with the frame or overwritten on the next run. Generators work because they are `Iterator`s.

### Native opcodes on Zend (phase 2, optional)

Zend has dedicated opcodes (`FE_RESET_R`, `FE_FETCH_R`, `FE_FREE`). They avoid four internal calls per step and match how PHP itself compiles `foreach`. The backend can use them once lowering marks every exit from the loop. `FE_RESET_R` leaves a live temporary that must be freed on every path out (`EXIT FOR`, `GOTO` to an outer label, `RESUME` into another statement, the `ON ERROR` catch block) and needs a live range for exceptions. A new IR form (`IterBegin`/`IterFetch`/`IterEnd` with explicit exit edges) would carry that information. Phase 1 is correct without it, so this is purely a performance step and should be measured first.

### IR interpreter

The array form needs nothing new. For PHP sources, `IterOpen` raises error 73 like the other interop functions.

## Errors

| Situation | Error |
|---|---|
| Source is neither `@` nor `name()` | compile error |
| Key variables given, but neither none nor one per dimension (dimensions known) | compile error |
| String key variable for a BASIC array | compile error (type mismatch) |
| `@` source that is not an array or `Traversable` | 13 |
| Key or value does not convert | 13 |
| Wrong number of key variables for an array parameter | 9 |
| Element removed by `REDIM`/`ERASE` during the loop | 9 |

## Tests

- Golden `zend` tests: arrays (list, associative, nested via `@`), `ArrayIterator`, a generator, an `IteratorAggregate`, `PasicArray`, key and value conversions including error 13 under `ON ERROR`/`RESUME NEXT`, `EXIT FOR`, `GOTO` out, nested loops, an empty array, and a generator that throws.
- Shared `interp` tests: BASIC arrays (1-D, 2-D, record arrays, parameters with unknown dimensions, `REDIM` inside the body).
- JIT and valgrind runs, particularly for iterators kept alive across `GOTO`.

## Open questions

1. Is `NEXT` the right terminator, or does a distinct `END FOREACH` read better for nested mixed loops? `NEXT` keeps `EXIT FOR` natural and matches Visual Basic.
2. Should plain objects iterate their public properties, as in PHP? The proposal says no, to keep section 10's rule that PASIC does not see the object model.
3. Should `null` iterate zero times instead of raising error 13? That is convenient for optional data, but hides mistakes. A `GET@`-style default (`FOREACH v$ IN rows@, \EMPTY@`) is not proposed.
