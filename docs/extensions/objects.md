# Objects: NEW and METHOD

`NEW` creates a PHP object, and `METHOD` calls a method. Both have the shape of a PHP function call: the class or object, the method name, the arguments, and a type suffix for the result. There is no `.` or `->` syntax for objects.

```basic
db@ = NEW@("PDO", "sqlite::memory:")
METHOD db@, "exec", "CREATE TABLE people (name TEXT, age INTEGER)"

stmt@ = METHOD@(db@, "prepare", "INSERT INTO people VALUES (?, ?)")
METHOD stmt@, "execute", \EXPLODE@(",", "Ann,34")

n% = METHOD%(METHOD@(db@, "query", "SELECT COUNT(*) FROM people"), "fetchColumn")
PRINT n%; "people"
```

## NEW

```
object@ = NEW@(class$ [, argument, …])
```

- The class name is a string: a literal such as `"PDO"` or `"App\Models\User"`, or a computed value. A leading `\` is allowed. Names are always fully qualified.
- The class is looked up when `NEW` runs, with autoloading, so classes from a [loaded](load.md) PHP file or a Composer autoloader work.
- The constructor runs with the arguments, which follow the [rules for PHP function arguments](php-functions.md#arguments).
- `NEW` always gives an `@` value. `NEW(…)` without a suffix means the same.
- `NEW` is a function only: there is no statement form.

An unknown class, an abstract class, an interface, or a non-public constructor is a PHP `Error` (ERR 255). Exceptions from the constructor propagate like those from PHP functions.

## METHOD

```
result = METHOD<suffix>(object, method$ [, argument, …])    ' function form
METHOD object, method$ [, argument, …]                     ' statement form
```

- **Object.** An `@` value holding an object calls an instance method. A **string** names a class and calls a static method:

  ```basic
  d@ = METHOD@("DateTimeImmutable", "createFromFormat", "Y-m-d", "2024-01-02")
  PRINT METHOD$(d@, "format", "l, j F Y")
  ```

  An `@` value that holds no object is error 13 (`Type mismatch: METHOD needs an object`).
- **Method name.** A string, usually a literal; it may be computed. PHP's method names are case-insensitive.
- **Result.** The function form needs a suffix (`$ % & ! # @`), and converts the result by the [result rules](php-functions.md#results). The statement form discards the result, whatever its type.
- Only public methods can be called. Calls to private, protected, or undefined methods go to `__call` / `__callStatic` if the class has one, and are a PHP `Error` (ERR 255) otherwise.
- Chained calls nest: `METHOD$(METHOD@(d@, "modify", "+1 day"), "format", "Y-m-d")`.

`NEW` and `METHOD` are functions only when followed by parentheses, so existing variables named `new$` or `method%` keep working. `METHOD` at the start of a statement is the statement form.

## Class constants

Class constants are imported with `CONST`, like other PHP constants:

```basic
CONST ASSOC% = \PDO::FETCH_ASSOC
CONST ATOM$ = \DateTimeInterface::ATOM
CONST CART$ = \Shop\Cart::class              ' "Shop\Cart"
cart@ = NEW@(CART$, "EUR")
```

## Properties

There is no syntax for properties. Use the class's methods, or PHP functions such as `\GET_OBJECT_VARS@(obj@)` and `\PROPERTY_EXISTS%(obj@, "name")`.

## Not supported

- Named arguments (`name: value`) and argument unpacking (`...`).
- Calling `\Class::method()` directly: write `METHOD@("Class", "method")`.

## Errors

| Situation | Error |
|---|---|
| `NEW` with a suffix other than `@`, or a class name that is not a string | compile error |
| `METHOD(…)` without a suffix, or fewer than two operands | compile error |
| Object operand is a number | compile error |
| Object operand at run time is neither an object nor a string | 13 |
| Unknown class or method, abstract class, non-public constructor or method | 255 (message in `ERR$`) |
| Wrong argument types or count | 13 / 5 |
| Result does not convert to the suffix | 13 |

The example `examples/addressbook.bas` is an address book in an SQLite database with PDO.
