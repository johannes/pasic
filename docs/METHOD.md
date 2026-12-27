# METHOD and NEW

Status: implemented (Zend backend; the IR interpreter raises error 73). Relates to DESIGN.md sections 8 (calling PHP functions), 8.1 (conversions), 9 (`@` values), and 10 (classes and methods).

## Motivation

DESIGN.md section 10 keeps PHP's object model out of the language: objects are opaque `@` values, and PHP-side wrapper functions call their methods. That keeps PASIC simple, but every method needs a wrapper written in PHP. Modern PHP APIs (PDO, `DateTime`, PSR interfaces, framework services) are mostly methods.

`METHOD` calls a method on an object directly, and `NEW` creates the object to start with. Both work without new syntax for objects (no `.`, `->`, or properties), in the same shape as calling a PHP function: the class or object, the method name, the arguments, and a type suffix for the result. Together with class constants in `CONST` (`CONST ATOM$ = \DateTimeInterface::ATOM`, already implemented), they cover typical PHP object APIs without PHP wrappers.

## Syntax

### NEW

```
object@ = NEW@(class-name [, argument, ...])
```

- `NEW` is a function with the fixed suffix `@`: an object is always opaque. `NEW(...)` without the suffix is the same thing. `NEW` and `METHOD` are functions only when written with parentheses, so older programs keep names such as `new$` for variables; for the same reason `NEW$(…)` and other suffixes are ordinary array or function names, not `NEW`.
- `class-name` is a string expression: `"PDO"`, `"App\Models\User"`, or a computed name. A leading `\` is allowed and ignored, as in PHP's fully qualified names. Class names are case-insensitive; there are no `use` imports, so names are always fully qualified.
- `argument`s follow the rules for PHP function arguments (DESIGN.md section 8.1), the same as for `METHOD`.
- `NEW` is an expression only. There is no statement form, because a discarded new object is almost always a mistake; write `dummy@ = NEW@(…)` if construction has wanted side effects.

### METHOD

Function form, for a result:

```
result = METHOD<suffix>(object, method-name [, argument, ...])
```

Statement form, when the result is not needed:

```
METHOD object, method-name [, argument, ...]
```

- `<suffix>` is the result type: `$`, `%`, `&`, `!`, `#`, or `@`, as for `\FUNC$()` calls and `GET$()`. The function form needs one; `METHOD(...)` without a suffix is a compile error ("METHOD needs a type suffix for its result").
- `object` is an `@` expression (the object), or a string expression (`$`) naming a class for a static method (`"DateTime"`, `"App\Models\User"`). The compile-time type decides: a string held in an `@` variable is not a class name (error 13 at run time).
- `method-name` is a string expression. It is usually a literal, but it may be computed, as with `call_user_func`. PHP method names are case-insensitive.
- `argument`s follow the rules for PHP function arguments (DESIGN.md section 8.1): values by value; `@` variables possibly by reference; whole arrays `name()` as `PasicArray`; no records.

Examples:

```basic
' PDO
db@ = NEW@("PDO", "sqlite::memory:")
CONST FETCH.ASSOC% = \PDO::FETCH_ASSOC
CONST FETCH.MODE% = \PDO::ATTR_DEFAULT_FETCH_MODE
METHOD db@, "setAttribute", FETCH.MODE%, FETCH.ASSOC%
METHOD db@, "exec", "CREATE TABLE t (name TEXT, n INTEGER)"
stmt@ = METHOD@(db@, "prepare", "INSERT INTO t VALUES (?, ?)")
METHOD stmt@, "execute", \EXPLODE@(",", "ann,3")
count% = METHOD%(METHOD@(db@, "query", "SELECT COUNT(*) FROM t"), "fetchColumn")

' DateTime: chained calls
d@ = \DATE_CREATE@("2024-05-06")
PRINT METHOD$(METHOD@(d@, "modify", "+1 month"), "format", "Y-m-d")

' Static methods: the class name as a string
now@ = METHOD@("DateTimeImmutable", "createFromFormat", "Y-m-d", "2024-01-02")
ok% = METHOD%("App\Validator", "isEmail", address$)

' The result of a void method is discarded by the statement form
METHOD logger@, "info", "started"

' Objects of your own PHP classes, from a loaded file
LOAD "cart.php"
cart@ = NEW@("Shop\Cart", "EUR")
METHOD cart@, "add", "apple", 3
PRINT METHOD#(cart@, "total")

' Exceptions are objects, too
ex@ = NEW@("InvalidArgumentException", "bad input")
PRINT METHOD$(ex@, "getMessage")
```

## Semantics

### NEW

- **Resolution.** The class is looked up at run time, with autoloading, as PHP's `new $name(...)` does; classes from `LOAD "x.php"` or a Composer autoloader work. An unknown class raises PHP's `Error` (`Class "…" not found`), ERR 255.
- **Construction.** The constructor runs with the arguments; a class without a constructor ignores arguments, as PHP's `new` does. Abstract classes, interfaces, traits, and enums cannot be instantiated (PHP `Error`, ERR 255). A private or protected constructor is not callable from PASIC (ERR 255); such classes have static factory methods, which `METHOD@("Class", "create", …)` calls.
- **Result.** A new object in an `@` value, with PHP's lifetime rules: it is freed when the last `@` variable or PHP reference to it goes away, and its destructor runs then.
- **Errors.** Exceptions from the constructor propagate like exceptions from PHP calls, and the object is not assigned.

### METHOD

- **Resolution.** The method is looked up at run time on the object's class, as PHP does for `$obj->$name(...)`. The call is made from outside any class, so only public methods are reachable: a private or protected method goes to `__call`/`__callStatic` when the class has one, and is an `Error` (ERR 255) otherwise. Static calls resolve the class at run time with autoloading, so classes from `LOAD "x.php"` or Composer work.
- **Object operand.** An `@` value holding an object calls an instance method. A string calls a static method of that class. Anything else (`null`, numbers, arrays, a non-object `@` value) raises error 13 (`Type mismatch: METHOD needs an object`) before the call starts. A value of another typed kind (`%`, `#`) is a compile error.
- **Result conversion.** The rules of section 8.1, the same as for `\FUNC%()`. The statement form discards the result without converting it, so it also works for methods that return arrays or objects. Using a `void` method in the function form gives `null`, which converts to 0, `""`, or `null`.
- **Errors.** PHP exceptions and errors propagate exactly as from PHP function calls. Under `ON ERROR` they map the same way: `TypeError` gives 13; `ArgumentCountError` and `ValueError` give 5; an undefined method (`Error: Call to undefined method …`) gives 255, with the message in `ERR$`.
- **Identity and lifetime.** Objects are handles, so passing `db@` around or assigning it to another `@` variable shares the object, as in PHP. A returned `$this` (fluent interfaces) is simply another reference to the same object.
- **Evaluation order.** The object, then the method name, then the arguments, from left to right. Then the call.

### Why not `obj@.method(...)` syntax?

- `.` already means record field access (`a(i).field`), and `->` would be a new operator kind. Both would need rules for chaining, properties, and precedence.
- A function-form keyword reuses everything the language has for PHP calls: the suffix decides the result type, the arguments convert the same way, and the parser needs no new expression grammar.
- If direct syntax is added later, it can lower to the same IR operation.

## Implementation

### NEW

- Parser: nothing new: `NEW@(…)` parses like any name with a suffix and arguments, as `GET$(…)` does. Lowering (`Lowerer::php_object_call`) treats it as an intrinsic and checks the suffix and the class-name type. A leading `\` of a literal class name is removed.
- IR: `[result (opaque) =] CallNew class, args...`, with arguments lowered like `CallPhp` arguments (shared code).
- Zend: PHP's own sequence, so the JIT knows it:

  | Class name | Opcodes |
  |---|---|
  | String literal | `NEW` (op1: CONST class name, with the lower-case literal and a runtime cache slot; result: VAR), `SEND_*` for the arguments, `DO_FCALL`; the VAR holds the new object |
  | Computed | `FETCH_CLASS` (op2: TMP name; result: VAR), then `NEW` with that VAR, the arguments, and `DO_FCALL` |

  `NEW` already starts the constructor call frame (without a constructor it skips a directly following `DO_FCALL`, or calls a dummy function that drops the arguments), so no `INIT_*` opcode is needed. `pass_two()` gives the result a live range (`ZEND_LIVE_NEW`), so an object whose constructor throws is freed.
- IR interpreter: error 73, like the other PHP operations.

### METHOD

#### Front end

- Parser: `METHOD` is registered as a statement (`METHOD expr, expr [, expr ...]`). The function form needs no new grammar: `METHOD$(...)` parses like any name with a suffix and arguments, as `GET$(...)` does. `METHOD` is a reserved word as a statement keyword, and function syntax is allowed for it the way it is for `PLAY(n)` and `SEEK(n)`.
- Lowering: a new IR operation next to `CallPhp`:

  ```
  [result (opaque) =] CallMethod object, name, args...
  ```

  `object` is an `Opaque` or `String` value. The lowering knows which kind it is, and records it in the instruction (instance or static). `name` is a string value. Arguments are lowered exactly like `CallPhp` arguments (shared code). The function form then converts the result with `FromPhp`, as `php_call()` does today.

#### Zend backend

PHP's own call opcodes are used, so the JIT handles these calls like PHP's own:

| Form | Opcodes |
|---|---|
| Instance, literal method name | `INIT_METHOD_CALL` (op1: the object's CV, op2: CONST name with its lower-case literal; two runtime cache slots) |
| Instance, computed name | `INIT_METHOD_CALL` with a TMP name operand |
| Static, literal class and method | `INIT_STATIC_METHOD_CALL` (CONST class name with the lower-case literal; CONST method) |
| Static, computed class | `FETCH_CLASS` into a VAR, then `INIT_STATIC_METHOD_CALL` with that VAR |

The same `SEND_VAL_EX` / `SEND_VAR_EX` sequence as `call_php()` follows, then `DO_FCALL`. The object check (error 13 for non-objects) is a `TYPE_CHECK` on the operand with a branch to `raise(13, "METHOD needs an object")`, like the overflow check. An object that is not already in a variable (a call result) is first assigned to a hidden CV `.obj`, because the check would consume a TMP; the CV is unset after the call, so the object is released as early as in PHP. `INIT_METHOD_CALL` itself would throw PHP's `Error` ("Call to a member function … on null"), which would map to ERR 255, not 13.

#### IR interpreter

`CallMethod` raises error 73 like the other PHP operations.

## Class constants

`CONST` imports class constants with `::`, written without blanks: `CONST SIDES% = \Shape::SIDES`, `CONST LEVEL% = \App\Config::LEVEL`. They follow the rules for other PHP constants (DESIGN.md section 6.2). Internal classes' constants (`\PDO::FETCH_ASSOC`, `\DateTimeInterface::ATOM`) are folded at compile time; others are looked up when used, which loads the class through autoloading. `\Name::class` gives the class name as a string at compile time, convenient for `NEW` and static `METHOD` calls: `CONST CARTCLASS$ = \Shop\Cart::class`. Enum cases are objects, so they cannot be `CONST` (error 13 when used); `\Class::method()` is not a call (compile error), because static methods are called with `METHOD`.

## Not supported: properties

Public property access (`PROPERTY$(obj@, "name")`, `PROPERTY obj@, "name", value`) would complete the object API. It is left out: most APIs use methods, and properties can be read with `\GET_OBJECT_VARS@` today. It would lower to `FETCH_OBJ_R` / `ASSIGN_OBJ` with the same patterns as `METHOD`.

## Errors

| Situation | Error |
|---|---|
| `NEW` with a suffix other than `@`, or a non-string class name | compile error |
| Unknown class, abstract class, interface, enum, non-public constructor | 255 (PHP `Error`; message in `ERR$`) |
| Constructor argument count or types wrong | 5 / 13 |
| `METHOD` function form without a suffix | compile error |
| Fewer than two operands | compile error |
| Object operand of a typed numeric kind | compile error (type mismatch) |
| Object operand at run time neither an object nor a string | 13 |
| Undefined method, not callable from outside (private), unknown class | 255 (PHP `Error`; message in `ERR$`) |
| Argument rejected by the method's types | 13 (`TypeError`) |
| Result does not convert to the suffix's type | 13 |

## Tests

- `tests/zend/objects.bas` (with `objects_lib.inc.php`): internal and user classes, namespaced, `::class`, and computed names, constructors with and without arguments, a throwing constructor, abstract and unknown classes, destructors running when the last `@` reference goes away; instance and static calls with literal and computed names, fluent chaining, `__call`, a by-reference `@` argument, the statement form, conversions and their failures, a non-object operand (13), and an undefined method (255), all under `ON ERROR`.
- `tests/ir/errors.bas`: the compile errors.
- `examples/addressbook.bas`: PDO and SQLite end to end, including `bindColumn` writing `@` variables by reference.
- Checked with the tracing JIT (`INIT_METHOD_CALL` uses runtime cache slots that the JIT specializes) and valgrind.

## Open questions

1. Should the method name be restricted to a literal? That would allow compile-time checks, but lose `call_user_func`-style dispatch. Both are allowed; literals get cache slots.
2. Static calls are decided by the operand's compile-time type (`$` versus `@`). Is that clear enough, or should they get a keyword of their own?
3. Should `NEW` also accept a class-constant expression directly, e.g. `NEW@(\Shop\Cart::class, …)`, without a `CONST`? That would mean allowing `\Name::class` (and perhaps other constants) in expressions in general.
4. Named arguments (`name: value`) and argument unpacking (`...`) are not supported.
