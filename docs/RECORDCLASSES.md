# Records as PHP classes

Status: implemented (Zend backend; the IR interpreter keeps records as values and raises error 73 where they meet PHP). User documentation: docs/extensions/records.md. This note records the design and where the implementation differs from the first draft. Relates to DESIGN.md sections 8.1 (conversions), 9 (`@` values), 12.1 (`PasicArray`), 18.2 (PHP calls PASIC procedures), and 24 (items 3 and 8), and to docs/PHPARRAYS.md.

## Motivation

A `TYPE … END TYPE` record was a PHP array, keyed by the upper-case field name. That works inside PASIC, but it stops at the border to PHP:

- Records could not be passed to PHP functions or methods (a compile error), so `\JSON_ENCODE$(p)`, `\VAR_DUMP(p)`, or handing a record to a PHP template was impossible.
- PHP code could not call a `SUB` or `FUNCTION` that has a record parameter (DESIGN.md section 24, item 8).
- Elements of record arrays were read-only from PHP (`PasicArray`), and PHP code that read one got an array with upper-case keys, no types, and no fixed-length padding.
- PHP had no way to make a record: a PHP library cannot return "a `Person`" to PASIC, and `PDO::FETCH_CLASS` could not fill one.

This design turns every `TYPE` into a PHP class and every record variable into an object of that class. The fields become typed properties, so PHP sees and enforces the field types, and fixed-length strings and nested records keep their QuickBASIC rules through property hooks and `readonly`. All records share one base class, `PasicRecord`, for what every record can do: construction with named fields, copying, arrays, and the binary image of `GET`/`PUT`.

For PASIC programs nothing changes: records are still values, `a = b` still copies, and `LEN`, `GET`, `PUT`, `SWAP`, and nested fields work as before.

## Summary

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

becomes, as PHP sees it:

```php
namespace pasic;

final class DateRec extends \PasicRecord {
    public int $day = 0;
    public int $month = 0;
    public int $year = 0;
}

final class Account extends \PasicRecord {
    private const LAYOUT = 'owner:s20,balance:d8,opened:@DateRec';
    public string $owner = "\0\0\0…" {          // 20 NUL bytes, as DIM gives
        set => \str_pad(\substr($value, 0, 20), 20);
    }
    public float $balance = 0.0;
    public readonly DateRec $opened;            // set up when the object is made
}
```

| PASIC | PHP |
|---|---|
| `TYPE Account` | `final class pasic\Account extends PasicRecord` |
| `INTEGER`, `LONG` field | `public int $field` |
| `SINGLE`, `DOUBLE` field | `public float $field` |
| `STRING * n` field | `public string $field` with a `set` hook that pads or cuts to `n` |
| Nested record field | `public readonly Inner $field`, an object of its own |
| `DIM a AS Account` | `$a = new pasic\Account()` (made by the runtime) |
| `a.balance` | `$a->balance` |
| `a = b` | the fields of `$b` copied into `$a` |
| Record passed to PHP | the object itself: PHP sees and changes the variable |
| `x@ = a` | a copy (`clone $a`) |
| `a = x@` | the fields copied from a `pasic\Account` object |

## The classes

### Names

- The class is `pasic\<TYPE name>`, as written in the `TYPE` statement: `pasic\Account`. That is the namespace of the procedures (`pasic\<name>`, DESIGN.md section 18.2). PHP's class names are case-insensitive, like BASIC's, and functions and classes have separate tables, so a `TYPE Point` and a `FUNCTION Point` do not clash. The declared spelling is kept because PHP shows it in `var_dump`, errors, and reflection.
- A property is named like its field, as written in the `TYPE`: `owner`, `balance`. BASIC code is still case-insensitive (`a.OWNER` is `$a->owner`); the compiler resolves the spelling. PHP's property names are case-sensitive, so PHP code uses the declared spelling.
- A `.` in a field name (`first.name`, allowed in QuickBASIC) becomes `_` (`$p->first_name`), because `$p->{'first.name'}` is unusable from PHP. If two fields then have the same name, that is a compile error.

### Field types

| Field | Property | Default |
|---|---|---|
| `INTEGER`, `LONG` | `int` | `0` |
| `SINGLE`, `DOUBLE` | `float` | `0.0` |
| `STRING * n` | `string`, `set` hook: `n` bytes (padded with spaces, or cut) | `n` NUL bytes, as before |
| `AS OtherType` | `readonly OtherType` | a new object, made with the record |

- Numeric fields are plain typed properties, **without hooks**. PASIC's own writes always have the right type already (the compiler converts before it stores), so PHP's type check costs nothing there, and both PASIC and PHP code use the VM's fast path for declared properties: a cached offset instead of the hash lookup of the old arrays. Reads and writes of numeric fields got faster (see Performance).
- **Writes from PHP follow PHP's typed-property rules**, not those of DESIGN.md section 8.1. Most cases agree: `"12"` becomes 12, `"abc"` and arrays are a `TypeError`, which PASIC sees as error 13. Three cases differ, and are documented: `true` becomes `1`, not `-1`; `null` is a `TypeError`, not 0; and `1.5` into an `int` field is truncated with PHP's deprecation notice (or a `TypeError` under `strict_types`), where PASIC raises error 13. Hooks on numeric fields could apply PASIC's rules exactly, but every PASIC access would then go through the hook. See the open questions.
- **Fixed-length strings** keep QuickBASIC's invariant, that a `STRING * n` field always has exactly `n` bytes, through a `set` hook. PHP's `$a->owner = "Ann"` stores `"Ann"` and 17 spaces, as `a.owner = "Ann"` does. Reading has no hook. PASIC's writes also go through the hook, a PHP function call: about three times slower than an array store was (see Performance). PASIC writes could call a runtime function that stores into the property slot directly, since the compiler has padded the value already; that is left until a program needs it.
- **Nested records** are separate objects, held in `readonly` properties. The object is made once, together with its parent, and never replaced. Its fields can change, from PASIC (`acc.opened.day = 3`) and from PHP (`$acc->opened->day = 3`, which `readonly` allows, because it is shallow). PHP's `$acc->opened = $other` is an `Error` ("Cannot modify readonly property"). PASIC's `acc.opened = d` is a record copy (below), not a property write. That way a nested record can never be shared between two parents, and it is never null.

### PasicRecord: the base class

`PasicRecord` is an abstract internal class of the extension (`src/zend/records.cpp`), next to `PasicArray` and `PasicError`. It has everything that is the same for all records. It works from the class's declared properties and its layout (below), so the generated classes have no methods of their own. Its object handlers make the nested records when an object is created (also by `new`, `PDO::FETCH_CLASS`, or reflection), clone them with the record, and refuse `unset()` of a field.

| Method | Purpose |
|---|---|
| `__construct(mixed ...$fields)` | `new pasic\Account(owner: "Ann", balance: 10.5)`: named arguments set fields, through the typed properties and hooks. A nested record takes a record of its class or an array of its fields (`opened: ['day' => 3]`). Unknown names and positional arguments are an `Error`. Without arguments it changes nothing, so `PDO::FETCH_CLASS` works (PDO sets the properties before it calls the constructor). |
| `clone` | Deep copy: the object handler clones the nested records too. |
| `copyFrom(PasicRecord $other): void` | Copies all fields from a record of the same class into this one. Nested records are copied into the existing objects. This is what PASIC's record assignment does. |
| `toArray(): array` | `[field => value]`, with nested records as nested arrays. |
| `static fromArray(array $fields): static` | The reverse: a new record, filled from an array whose keys are field names. Missing keys keep their defaults, unknown keys are an `Error`. |
| `toBytes(): string`, `fromBytes(string $bytes): void` | The binary image that `PUT` writes and `GET` reads, field by field (`MKI$`, `MKL$`, `MKS$`, `MKD$`, fixed strings). PHP code can then read and write QuickBASIC random-access files. |
| `static size(): int` | `LEN` of a record of this class, in bytes. |
| `__set()` | `Error`: a record has no other fields. (`unset()` of a field is an `Error` too, from the object handler: PHP would leave a typed property uninitialized.) |

Other things need no code at all, because the fields are public, declared properties: `json_encode()`, `var_export()`, `(array)` casts, `foreach` over a record, `serialize()`, `==` (same class and equal fields), and reflection, which shows the types, the `.bas` file, and the line of the `TYPE`.

**Why a base class rather than an interface:** most of the shared behavior has a single implementation for all records (the constructor, `copyFrom`, `toBytes`), and only an internal class can provide it without generating code for every `TYPE`. PHP code that only needs to recognize records tests `$x instanceof PasicRecord`. The generated classes are `final`: a subclass from PHP could add hooks or a constructor that break the layout that PASIC relies on.

**What it does not do:** records do not implement PHP interfaces, and they have no methods written in BASIC. `PasicArray` and `PasicRecord` share no interface either, because they share no operations beyond `toArray()`.

### Layout

Each class has a private constant `LAYOUT`: every field's property name and kind, `i2`/`i4` (`INTEGER`/`LONG`), `d4`/`d8` (`SINGLE`/`DOUBLE`), `sN` (`STRING * N`), or `@Class` for a nested record (`owner:s20,balance:d8,opened:@DateRec`). The runtime keeps the parsed layout of every class of the request (fields, property slots, sizes) for `copyFrom`, `toBytes`, `size`, the nested records, and the check below, so that `PasicRecord`'s C code works on any record without reflection.

### Declaring the classes

A program and the files it `LOAD`s share their `TYPE`s already (DESIGN.md section 16). Across separately included files there is a new question: two `.bas` files of one request may both declare `TYPE Point`. This is common, for example with a library that is also loaded by another library. The rule:

- The same name with the **same layout** is the same class: the second file uses the class of the first.
- The same name with a **different layout** is an error, which names both files: a compile error when the compiler sees both declarations (within one program and its `LOAD`s), and otherwise a `PasicError` when the second file is included.

The check must happen when the file runs, not when it is compiled, because opcache compiles and caches each file once, without the files that a later request includes with it. A class compiled into the file's class table would make opcache fail with "Cannot declare class" when it loads the cached file after another file declared the class.

So the module code declares the classes itself when it starts, with the runtime function `record_class(class, layout, line, file)`, one call per `TYPE`. It does nothing if a class of that name with the same `LAYOUT` exists already, and raises the error (`PasicError` 10, "Duplicate definition", naming both files) if a class of that name exists with another layout, or is not a PASIC record at all. Otherwise it generates the PHP declaration shown in the summary and compiles it with `zend_compile_string()`, under the `.bas` file's name and with the class on the `TYPE`'s line, so reflection shows where the `TYPE` is. The draft's plan, to build the class entry by hand at compile time, would have meant writing hooks and their op_arrays without PHP's compiler; a declaration in PHP source gets typed properties, hooks, `readonly`, and reflection exactly as PHP makes them.

PHP destroys user classes at the end of every request, so this happens once per request and `TYPE`, which costs a few microseconds each (a small class compiled from a string; opcache does not cache it).

## Records in PASIC

### Variables, arrays, and assignment

- `DIM a AS Account` makes an object (runtime function `RecordNew`, which takes the value layout for the interpreter and the class for Zend). So do procedure entry and `STATIC` records on the first call, as before.
- `DIM a(1 TO n) AS Account`, `REDIM`, and `ERASE` make one object per element, eagerly, in the runtime's `dim` and `array_reset`. Before, the elements were copy-on-write copies of one template, which cost almost nothing until they were written. A large record array now costs more memory and time at `DIM`: about 0.15 µs per element (see Performance). Elements created on first use would avoid that, at the cost of a check on every element access; that is left open.
- **The invariant: a record object belongs to exactly one PASIC variable or array element**, for as long as that exists. PASIC never stores the same object in two places. PHP code may hold more handles to it (below).
- `a = b`, `a(i) = b`, `a = b(j).inner` copy the fields into the existing object of the target (runtime function `RecordAssign`). This keeps the invariant, and PHP code that holds the target object sees the new values, as it would for the variable.
- `SWAP a, b` of whole records exchanges their fields (`RecordSwap`), not their objects: a nested record's object cannot be replaced (it is `readonly`), and each object stays with its variable.
- `GET`/`PUT`, `LEN`, `FOREACH` over an array of records (which copies into the loop variable), `READ` into fields, and `SWAP` of fields work as before, on the properties.
- `LSET` and `RSET` on a fixed-length field are assignments: the field's length is known, so `LSET` pads and `RSET` pads on the left, without the runtime's by-reference `LSET`. A hooked property cannot be passed by reference.
- `FOREACH` over an array of records walks a copy-on-write snapshot of the array, as for other arrays. The snapshot holds the same element objects, so changes to the fields of later elements inside the loop are visible to it (they were not before).

### Procedures

PASIC passes arguments by reference. A record argument is passed as its object (the IR marks it with `ir::Arg::record`), not as a PHP reference: a reference to a nested record's `readonly` property is not possible, and none is needed, because an assignment to the parameter copies fields into the object. Field changes and whole-record assignments reach the caller, as before. Expressions cannot be records (no record functions in QuickBASIC), so no copies are needed. The interpreter ignores the mark and passes the place, as for any argument.

### PHP calls with records

Lifting the compile error:

```basic
DIM p AS Person
p.name = "Ann": p.city = "Berlin"
PRINT \JSON_ENCODE$(p)                  ' {"name":"Ann","city":"Berlin"}
\VAR_DUMP(p)
METHOD view@, "render", "person.html", p
```

- A record argument is **the object itself**, not a copy: if PHP changes `$p->city`, PASIC sees the change afterwards. This is the same sharing as for whole arrays, which PHP gets as a `PasicArray`. A PHP function that keeps the object (`$this->person = $p`) keeps the live record, and later changes from PASIC are visible to it. PHP code that wants a snapshot clones it.
- A record field (`p.city`) is an ordinary value argument, as before.
- PASIC sends a record as a value (the object handle), never as a PHP reference, so a PHP function with a by-reference parameter (`&$x`) cannot replace the record with something else.

### Records and `@`

- `x@ = p` stores **a copy** (`clone`). `=` copies in BASIC, and a `@` variable must not become a second owner of `p`'s object. A shared object is available when it is needed: pass `p` to PHP.
- `p = x@` copies the fields from `x@`. That must be an object of `p`'s class (`instanceof`), otherwise it is error 13 with a description of the value. Because the class is final, there are no subclasses to think about.
- `x@ = NEW@("pasic\Person")` works as for any class, and is a way to make a record value in an `@` array or a PHP collection. (PASIC calls have no named arguments, so fields are set afterwards, or from PHP.)
- Arrays are not records: `p = row@` with a PHP array is error 13. From an array, use the static method: `p = METHOD@("pasic\Person", "fromArray", row@)`.

Example: a database row as a record, with PDO creating the object (examples/addressbook.bas and the website example do this):

```basic
CONST PERSONCLASS$ = \pasic\Person::class
DIM person AS Person
q@ = METHOD@(db@, "query", "SELECT name, city FROM people")
DO
    row@ = METHOD@(q@, "fetchObject", PERSONCLASS$)
    IF NOT \IS_OBJECT%(row@) THEN EXIT DO
    person = row@
    PRINT person.name, person.city
LOOP
```

PDO sets the properties by column name, so the columns must be spelled like the fields (`SELECT Name AS name`). Columns that are not fields would be dynamic properties, which `__set` rejects. A `NULL` column is a `TypeError`, because the properties are not nullable.

## PHP calling PASIC

### Record parameters

This settles the open half of DESIGN.md section 24, item 8:

```basic
SUB Greet (p AS Person)
    PRINT "Hello, "; RTRIM$(p.name)
    p.greeted = p.greeted + 1
END SUB
```

```php
$p = new pasic\Person(name: "Ann");
pasic\greet($p);
echo $p->greeted;          // 1: the procedure changed the object
```

- A record parameter takes an object of its class: the entry check (`RecordCheck` in the prologue) replaces the conversion of scalar parameters. Anything else is a `PasicError` with code 13. Because objects are handles, the procedure changes the caller's object, which is the by-reference semantics that PASIC gives its own callers. That holds whether PHP passes a variable or an expression.
- The parameter has no PHP type in the signature, for the same reason as scalar parameters (DESIGN.md section 18.2: the JIT and typed "prefer reference" parameters). The check is in the procedure's prologue.
- Arrays of records as parameters remain open, as for other arrays.

### PasicArray of records

- `$a[3]` and `$a->get(3)` return the element's object, live. PHP can change its fields.
- `$a[3] = $record` copies the fields into the element's object (`copyFrom`): it is no longer an error. A value of another class is a `TypeError`.
- `toArray()` returns the objects, not copies. Iteration does the same.

### Globals

Module-level record variables are PHP globals (DESIGN.md section 24, item 3), so `$GLOBALS['ACC']` is the `pasic\Account` object. PHP code that replaces the global with another value breaks the PASIC program, as it can with arrays: the next field access is a PHP `Error` or warning. PASIC does not check every access for this.

Implementing this showed that a record `acc` and an opaque variable `acc@` were the same PHP variable, because neither type added a character to the variable's name. Opaque variables now end in `@` (`ACC@`), as `%`, `$`, and `#` variables end in theirs.

## Implementation

### IR and lowering

- Field steps of a `Place` path are string constants, the PHP property name; array keys are integers. The Zend backend tells them apart by that, so the IR needed no new step kind.
- The lowerer's `RecordType` has the PHP class name, the PHP name of each field (`RecordField::php`), the value layout `spec` for `RecordNew` (used by the interpreter), the class `layout`, and the `TYPE`'s location.
- New runtime functions (`src/ir/runtime_functions.hpp`): `RecordClass` (module start), `RecordAssign`, `RecordSwap`, `RecordToPhp` (`x@ = p`), `RecordFromPhp` (`p = x@`), and `RecordCheck` (record parameters). Record assignments in `store()` lower to `RecordAssign` or `RecordFromPhp`; a record stored in an opaque place converts with `RecordToPhp`. Initialization (`DIM`, statics) still assigns the new record directly.
- `ir::Arg::record` marks a record passed by reference; see Procedures.
- The IR interpreter keeps its own record representation (maps of fields, copied on write): `RecordAssign` and `RecordSwap` assign and exchange the values, `RecordClass` and `RecordCheck` do nothing, and `RecordToPhp`/`RecordFromPhp` raise error 73. It runs the same golden tests (`tests/zend/records.bas`).

### Zend backend

- Field access: `FETCH_OBJ_R`, `FETCH_OBJ_W`, `ASSIGN_OBJ`, with constant property names and three cache slots each, as PHP compiles `$a->field`; `FETCH_OBJ_W` with `ZEND_FETCH_REF` + `SEND_REF` for a field passed by reference.
- `record_class` gets the `TYPE`'s file name from `Module::files`, and the index of PASIC's frameless handlers (see Performance).
- Runtime functions with a frameless variant for their number of arguments are called with `FRAMELESS_ICALL_n`, when all arguments are values or records.

### Runtime

- `src/zend/records.cpp`: `PasicRecord`, its object handlers, the request's table of record classes and their layouts, the generated class declaration, and the runtime functions.
- The runtime's `dim` and `array_reset` make an object per element when the default value is a record.
- `PasicArray` (`src/zend/interop.cpp`): assigning an element of a record array copies the fields (`assign_record`).

### Compatibility

- PASIC programs behave as before. The golden tests pass unchanged, and pass under opcache with the tracing JIT, also from opcache's cache.
- PHP code that looked at records as arrays (`$GLOBALS['P']['X']`, or elements of a record `PasicArray`) breaks. That representation was documented only as the current state, and the project is pre-1.0.
- What was a compile error (records passed to PHP) now works, and so does what was a PHP `Error` (writing record array elements).

### Tests

- `tests/zend/records.bas` (both backends): nested records, copies, `SWAP`, `LSET`/`RSET` on fields, records passed to SUBs, `ERASE`.
- `tests/zend/record_objects.bas`: records passed to PHP, `@` copies in both directions, `PasicArray` of records, error 13 for wrong values.
- `tests/zend/record_classes.php`: reflection, the constructor and its errors, the hook, `readonly`, `clone`, `copyFrom`, `toArray`/`fromArray`, `toBytes`/`fromBytes`/`size`, record parameters called from PHP, the same `TYPE` in two files, and a conflicting one.
- examples/addressbook.bas, examples/reflection.bas, and the website example use `PDO::fetchObject` and reflection on records.

### Performance

Measured with PHP 8.4 in the dev container, the array records before this change against the objects, with `pasic.so` built as `Release` (`build.sh` builds without optimization, which makes the runtime's C++ several times slower) and the best of five runs:

| Loop | Arrays | Objects | Arrays, JIT | Objects, JIT |
|---|---|---|---|---|
| 2,000,000 × two numeric field updates | 188 ms | 130 ms | 114 ms | 89 ms |
| 200,000 × element field writes `big(i).x = i` | 53 ms | 14 ms | 47 ms | 10 ms |
| 500,000 × fixed-length string writes | 19 ms | 55 ms | 13 ms | 49 ms |
| 500,000 × record copies `q = p` | 16 ms | 26 ms | 9 ms | 18 ms |
| `DIM big(1 TO 200000)` | 2 ms | 17 ms | 2 ms | 17 ms |

Field access is faster: a cached property offset instead of a hash lookup, and no separation of the array. Fixed-length writes pay for the hook, record copies for a runtime call (where an array copy was a reference count), and `DIM` for one object per element.

What makes the record operations cheaper:

- **Frameless calls.** `record_assign`, `record_swap`, `record_check`, `record_to_php`, and `record_from_php` have frameless variants (PHP 8.4), and the backend calls them with `FRAMELESS_ICALL_n`: no call frame, the arguments are the opcode's operands. The opcodes name the handler by its index in PHP's table, which depends on the extensions loaded before PASIC; `record_class` gets the index the file was compiled with and stops with an error if it differs, so a file from opcache's file cache cannot call the wrong function.
- **Object handlers per class.** Every record class has its own copy of the object handlers, followed by a pointer to its layout, so `copy_fields` and the other operations find the layout from `obj->handlers`, without a lookup. Because PHP frees the last objects after the module's RSHUTDOWN, a request's layouts (and with them the handlers) are freed when the next request starts.
- Strings are not copied: a fixed-length field's string is shared, with PHP's reference count, until one of the records changes it.

**Lazy elements with PHP's lazy objects** do not help `DIM`: a lazy ghost is a full object, property slots included, plus bookkeeping. Measured in PHP 8.4, making 200,000 ghosts takes 28 ms and 180 bytes each, against 18 ms and 116 bytes for ordinary objects. `DIM` already costs what PHP needs to make the objects (17 ms for 200,000).

## Open questions

1. **PASIC's conversion rules for PHP writes to numeric fields.** With plain typed properties, PHP writes follow PHP's rules (`true` is 1, `null` is an error, fractions are truncated with a deprecation). `set` hooks on every numeric field would apply DESIGN.md section 8.1 exactly, at the cost of a hook call on every access: the fixed-length string row of the benchmark shows what that costs. Plain properties are kept.
2. **Lazy elements for large record arrays**, if eager objects turn out to cost too much in real programs. This means elements that are `null` until first used, and a check on every element access, in compiled code and in the runtime (`PasicArray`, `FOREACH`, `GET`/`PUT`, `SWAP`, `ERASE`, `REDIM PRESERVE`); PHP's lazy objects cost more than eager ones (see Performance).
3. **Faster fixed-length writes from PASIC**, by storing into the property slot directly, since the compiler has padded the value already.
4. **Records as `FUNCTION` results.** QuickBASIC has none. With objects they would be easy, and useful for PHP callers (`function load(): pasic\Person`). This is left for later, as a PASIC extension.
