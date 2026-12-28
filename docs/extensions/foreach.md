# FOREACH

`FOREACH` walks the elements of a BASIC array, a PHP array, or a PHP iterator, and puts each key and value into ordinary typed variables.

```
FOREACH [key, …,] value IN source
    statements
NEXT [value]
```

`FOR EACH` (two words, as in Visual Basic) means the same.

## Sources

The source is one of:

- **A BASIC array**, written with empty parentheses as when it is passed to a `SUB`: `names$()`. (Without them, `names$` would be the scalar variable of that name.)
- **An `@` value** that holds a PHP array or a `Traversable` object (an `Iterator`, an `IteratorAggregate`, a generator, a `PasicArray`). The source can be any `@` expression, also a PHP call.

## Keys and values

With one variable, the loop gives the values. With more, the last variable gets the value and the ones before it get the key, in PHP's order (`foreach ($a as $k => $v)`):

```basic
FOREACH word$ IN \EXPLODE@(" ", "the quick brown fox")
    PRINT UCASE$(word$)
NEXT

scores@ = MAP@("ann", 12, "bob", 7)
FOREACH name$, points% IN scores@
    PRINT name$; points%
NEXT
```

- A PHP source has one key. A BASIC array has one key per dimension, the subscripts:

  ```basic
  DIM grid#(1 TO 3, 0 TO 4)
  FOREACH row%, col%, cell# IN grid#()
      IF cell# > 0 THEN PRINT row%; col%; cell#
  NEXT
  ```

- The variables can be plain variables, array elements, or record fields. Their types (suffix, `DEFtype`, `AS`) decide how keys and values are converted, by the [result rules for PHP calls](php-functions.md#results). A value that does not convert is error 13.
- An `@` value variable keeps the element as it is, so nested arrays can be walked in turn:

  ```basic
  FOREACH row@ IN METHOD@(db@, "query", "SELECT name, city FROM people")
      FOREACH column$, value$ IN row@
          PRINT column$; " = "; value$
      NEXT
  NEXT
  ```

- For an array of records, the value variable is a record of the same `TYPE`.

To read one element, a loop is not needed: `ITEM$(row@, "city")` reads it by its key, and `HASITEM%` tests for it ([PHP arrays](arrays.md)). `FOREACH` is for visiting every element.

## Rules

- The source is evaluated once, before the loop starts.
- The loop walks a **snapshot**: changing the array (or the PHP variable) inside the loop does not change which elements the loop visits. To change elements of a BASIC array, assign through the subscripts: `grid#(row%, col%) = 0`.
- BASIC arrays are visited in storage order: the last subscript changes fastest. The keys are the real subscripts, so `OPTION BASE` and `lower TO upper` bounds are respected.
- If there are no elements (an empty PHP array, an array freed by `ERASE`), the body does not run and the variables keep their values. After the loop, they hold the last element.
- `EXIT FOR` leaves the loop, and `GOTO` out of the loop is allowed. `GOTO` or `GOSUB` into the body of a loop over a PHP value is a compile error.
- Under `ON ERROR`, `RESUME NEXT` after a failed conversion continues with the next element. An exception thrown by the iterator itself (for example, by a generator) continues after the loop.
- Key variables for a BASIC array must be numeric, and there must be one per dimension (a compile error, or error 9 for array parameters whose dimensions are only known at run time).

## What is not iterated

`null`, numbers, strings, and objects that are not `Traversable` give error 13 (`… cannot be iterated`). Unlike PHP, the public properties of a plain object are not walked. There is no by-reference form (PHP's `foreach ($a as &$v)`).

## Speed

On PHP, a `FOREACH` over a PHP value compiles to the same opcodes as PHP's own `foreach`, so opcache and the JIT handle it the same way.
