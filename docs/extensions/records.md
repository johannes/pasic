# Records in PHP

Every `TYPE` is a PHP class, and every record is an object of it. PHP code can read and change records, create them, pass them to PASIC procedures, and inspect them with reflection. PASIC programs see no difference: records are still values, and assignment still copies them.

```basic
TYPE DateRec
    day AS INTEGER
    month AS INTEGER
    year AS INTEGER
END TYPE

TYPE Account
    owner AS STRING * 20
    balance AS DOUBLE
    opened AS DateRec
END TYPE
```

PHP sees these classes:

```php
final class pasic\DateRec extends PasicRecord {
    public int $day = 0;
    public int $month = 0;
    public int $year = 0;
}

final class pasic\Account extends PasicRecord {
    public string $owner { set; }      // always 20 bytes
    public float $balance = 0.0;
    public readonly pasic\DateRec $opened;
}
```

## The classes

| PASIC | PHP |
|---|---|
| `TYPE Account` | `final class pasic\Account extends PasicRecord` |
| `INTEGER`, `LONG` field | `public int $field = 0` |
| `SINGLE`, `DOUBLE` field | `public float $field = 0.0` |
| `STRING * n` field | `public string $field`, with a `set` hook that pads with spaces or cuts to `n` bytes. It starts as `n` NUL bytes. |
| Nested record field | `public readonly Inner $field`: an object of its own, made with the record |

- The class and property names are spelled as in the `TYPE` statement. BASIC is case-insensitive (`acc.OWNER` is `$acc->owner`), PHP's property names are not. A `.` in a field name becomes `_`: `first.name` is `$p->first_name`.
- Writes from PHP follow PHP's rules for typed properties: `"12"` becomes 12, but `"abc"` and `null` are a `TypeError`, and `true` becomes 1, not -1.
- A nested record can change (`$acc->opened->day = 3`), but not be replaced: `$acc->opened = $d` is an `Error`. Use `$acc->opened->copyFrom($d)`.
- Reflection shows the `.bas` file and the line of the `TYPE` (`ReflectionClass::getFileName()`, `getStartLine()`). examples/reflection.bas prints it for a record.
- `json_encode()`, `var_dump()`, `(array)`, `foreach`, `serialize()`, and `==` work as for any object with public properties.

A class is declared when the program that has the `TYPE` starts. Two `.bas` files of one request can have the same `TYPE`: if the fields are the same, they share the class; otherwise the second file stops with `PasicError` 10 ("Duplicate definition"), naming both files. PHP code can only use a record class after a file with that `TYPE` has run.

## PasicRecord

All records extend the abstract class `PasicRecord`. PHP code can test `$x instanceof PasicRecord`. The record classes are final, and PHP classes cannot extend `PasicRecord`.

| Method | Purpose |
|---|---|
| `new pasic\Account(owner: "Ann", balance: 10.5)` | A record. Fields are given by name; the others keep their defaults. A nested record takes a record or an array of its fields: `opened: ['day' => 3]`. Unknown fields and positional arguments are an `Error`. |
| `clone $acc` | A copy, with copies of the nested records |
| `$acc->copyFrom($other)` | Copies all fields from a record of the same class into this one, as PASIC's `acc = other` does |
| `$acc->toArray()` | `['owner' => …, 'balance' => …, 'opened' => ['day' => …, …]]` |
| `pasic\Account::fromArray($array)` | A new record from such an array. Missing keys keep their defaults. |
| `$acc->toBytes()`, `$acc->fromBytes($bytes)` | The bytes that `PUT` writes and `GET` reads, so PHP can read and write QuickBASIC random-access files |
| `pasic\Account::size()` | `LEN` of the record in bytes |

A record has no other properties: setting one is an `Error`, and so is `unset()` of a field.

## Records as PHP arguments

A record passed to a PHP function or method is the object itself, not a copy: when PHP changes a field, the BASIC variable has changed.

```basic
DIM acc AS Account
acc.owner = "Ann"
PRINT \JSON_ENCODE$(acc)        ' {"owner":"Ann                 ","balance":0,…}
METHOD view@, "render", "account.html", acc
```

A PHP function that keeps the object keeps the live record. PHP code that wants a snapshot clones it. A field (`acc.owner`) is passed as its value, like any variable.

## Records and @ values

- `x@ = acc` stores a copy of the record in `x@`.
- `acc = x@` copies the fields from `x@`, which must be an object of the record's class. Anything else, including a PHP array, is error 13. For an array, use `acc = METHOD@(PERSONCLASS$, "fromArray", row@)`.
- `NEW@(ACCOUNTCLASS$)` makes a new record as an `@` value, for example for a PHP collection.

To name a record class in BASIC, use a constant: `CONST ACCOUNTCLASS$ = \pasic\Account::class`.

### Database rows as records

PDO's `fetchObject` fills an object of a class by column name, so it can make records:

```basic
TYPE Person
    id AS LONG
    name AS STRING * 10
    city AS STRING * 10
    age AS INTEGER
END TYPE
CONST PERSONCLASS$ = \pasic\Person::class

DIM p AS Person
q@ = METHOD@(db@, "query", "SELECT id, name, city, age FROM people")
DO
    row@ = METHOD@(q@, "fetchObject", PERSONCLASS$)
    IF NOT \IS_OBJECT%(row@) THEN EXIT DO
    p = row@
    PRINT p.id; p.name; p.city; p.age
LOOP
```

- The columns must be spelled like the fields (`SELECT Name AS name`). A column that is not a field is an `Error`.
- Text longer than a `STRING * n` field is cut, as in BASIC.
- A `NULL` column is a `TypeError`, because the properties cannot be `null`. Use `COALESCE(phone, '')` in the query.

examples/addressbook.bas and the [website example](../examples/website.md#showing-one-address-a-row-as-a-record) do this.

## Records as parameters

PHP can call a `SUB` or `FUNCTION` with record parameters. It passes a record object of the parameter's class, and the procedure changes that object:

```basic
SUB Deposit (acc AS Account, amount#)
    acc.balance = acc.balance + amount#
END SUB
```

```php
$acc = new pasic\Account(owner: "Ann");
pasic\deposit($acc, 5);
echo $acc->balance;            // 5
```

An object of another class, or any other value, is a `PasicError` with code 13.

## Arrays of records

A whole array of records passed to PHP is a [`PasicArray`](php-functions.md#arrays) whose elements are the record objects: `$a[2]->x = 5` changes the element. Assigning an element (`$a[2] = $record`) copies the fields of a record of the same class into it; anything else is a `TypeError`.

## Module-level records

Module-level record variables are PHP globals named like the variable in upper case: `$GLOBALS['ACC']` is the `pasic\Account` object of `acc`. Do not replace it with another value.

## Without PHP

The `pasic --run` interpreter runs records as values, as QuickBASIC does. Passing a record to PHP and converting it to or from `@` raise error 73 (`Advanced feature unavailable`) there.
