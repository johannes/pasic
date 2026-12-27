# PASIC — Language and Extension Design

## 1. Project overview

PASIC is a BASIC dialect implemented as a native PHP 8 extension.

Its primary language reference is QuickBASIC 4.5, adapted for integration with PHP. PASIC aims to compile BASIC source code into Zend opcodes so that the Zend VM executes PASIC programs.

The project has two interoperability directions:

- PASIC programs can call PHP functions.
- Starting with V2, PHP programs can call exported PASIC functions as regular PHP function calls.

The design prioritizes native Zend VM execution, a PHP-independent language front end, and a clearly isolated PHP integration layer.

The original PASIC implementation is a useful proof of concept and historical reference, but the new implementation targets PHP 8 rather than PHP 5.

## 2. Architectural principles

The Zend VM is the execution engine. PASIC does not introduce a separate interpreter or standalone virtual machine.

The architecture consists of three main parts:

1. **Language front end:** Reads and processes PASIC source independently of PHP.
2. **Zend compilation backend:** Translates the language representation into Zend opcodes.
3. **PHP extension integration:** Provides PHP interoperability, runtime helpers, value management, and extension registration.

The language front end must not depend on PHP or Zend types and APIs.

## 3. Compiler architecture

### 3.1 PHP-independent front end

The following components are independent of PHP:

- Source reader
- Lexer
- Parser
- Abstract syntax tree (AST)
- Semantic analysis
- Intermediate representation (IR)

They understand PASIC syntax and semantics, including syntax for PHP interoperability, but do not use Zend structures or APIs.

The IR represents operations and control flow in a form suitable for compilation.

### 3.2 Zend compilation backend

The backend translates the IR into Zend opcodes.

Native Zend opcodes should be used wherever practical, including:

- Arithmetic
- Comparisons
- Conditional branches
- Variable operations
- Function calls
- Return operations
- Basic control flow

Runtime helpers should be reserved for operations that need PASIC-specific behavior or PHP integration, including:

- PRINT formatting
- INPUT
- PASIC arrays
- DATA, READ, and RESTORE
- Opaque PHP values
- Superglobal access
- Error handling
- Other operations that cannot be represented cleanly with native opcodes

The backend must isolate PHP-version-specific opcode generation and compiler interfaces behind a compatibility layer. Zend opcode-generation internals and APIs can change between PHP versions. The implementation must not depend unnecessarily on private structures or hard-coded opcode layouts.

### 3.3 Extension integration

The native extension is responsible for:

- Recognizing and loading PASIC source files
- Integrating PASIC compilation with PHP
- Managing Zend values and references
- Providing runtime helper functions
- Registering PHP-visible PASIC classes and functions
- Translating errors between PASIC and PHP
- Managing execution and memory lifetimes

## 4. Source files and syntax

PASIC source files use the `.bas` extension.

Line numbers are not mandatory. The language uses labels for jump destinations.

Example:

```basic
START:
    PRINT "Hello, world!"
    GOTO START
```

Keywords, variable names, function names, and labels are case-insensitive in PASIC.

PHP names follow PHP's normal resolution rules. PHP function calls must be fully qualified.

## 5. Type system

PASIC uses type suffixes:

| Suffix | Type | Meaning |
|---|---|---|
| `$` | String | String value |
| `%` | Integer | Native PHP integer/platform integer |
| `#` | Double | Floating-point double |
| `@` | Opaque PHP value | Any PHP value stored as a zval |
| None | Double | Default numeric type |

There is no Boolean type or Boolean suffix. Boolean results and values are represented as integer `0` or `1`.

Single-precision `!` is not supported.

PASIC integer values use the native PHP integer size, not QuickBASIC's historical 16-bit integer representation.

`LET` is optional.

Examples:

```basic
LET NAME$ = "PASIC"
COUNT% = 10
PRICE# = 19.95
```

## 6. Variables and constants

Variable names are case-insensitive.

A variable's suffix determines its declared type. Variables without a suffix default to double.

Constants are declared with `CONST` and are immutable.

### 6.1 Importing PHP constants

PHP constants are imported explicitly:

```basic
CONST PHP_INT_MAX = \PHP_INT_MAX
CONST PHP_VERSION$ = \PHP_VERSION
CONST DIRECTORY_SEPARATOR$ = \DIRECTORY_SEPARATOR
```

The PHP constant expression must be fully qualified.

Once imported, the alias is an immutable PASIC constant. PHP constants cannot be referenced directly elsewhere in PASIC source.

The PHP integration layer resolves imported constants during compilation, preparation, or execution, according to the implementation's loading model.

## 7. Function definitions and calls

PASIC supports typed function declarations and function calls.

The return type is specified by the function name suffix.

Example:

```basic
FUNCTION CalculateTax#(amount#, rate#)
    CalculateTax# = amount# * rate# / 100
END FUNCTION
```

Function names are case-insensitive.

The function-call suffix specifies the expected return type.

## 8. Calling PHP functions from PASIC

PASIC can call PHP functions using fully qualified PHP function names, prefixed with a backslash.

Examples:

```basic
RESULT# = \SQRT#(144)
LENGTH% = \STRLEN%("Hello")
TEXT$ = \STRTOUPPER$("hello")
CONNECTION@ = \DATABASE_CONNECT@()
```

The suffix indicates the expected PASIC result type. It is not part of the PHP function name used for resolution.

For example, `\STRLEN%` resolves to the PHP function `strlen`.

Unqualified PHP function calls are not supported. There is no implicit fallback to global PHP functions.

### 8.1 Argument and return conversion

PHP functions are invoked through Zend's function lookup and invocation mechanisms.

Where possible, PHP arginfo and type information should be used for argument validation.

Return values are converted according to the requested PASIC type:

- PHP integers map to PASIC integers.
- PHP floating-point values map to PASIC doubles.
- PHP strings map to PASIC strings.
- PHP Booleans map to integer `0` or `1`.
- A `PasicArray` maps to a PASIC array.
- The `@` suffix accepts any PHP value as an opaque value.

Unsupported or lossy conversions must produce runtime errors rather than silently discarding information.

Void-returning PHP functions can be called as statements, but cannot be used as value expressions.

PHP exceptions raised during calls must be handled by the PASIC runtime integration. Where appropriate, they become PASIC runtime errors while preserving the original PHP exception and source context.

## 9. Opaque PHP values (`@`)

The `@` type represents an opaque PHP value.

An `@` variable can hold any PHP value, including:

- Objects
- PHP arrays
- Strings
- Integers
- Doubles
- Booleans
- Null
- Resources

The implementation uses PHP 8 `zval` storage.

PASIC does not inspect the internal structure of an opaque value. It does not provide direct PHP array indexing, object property access, or method invocation on `@` values.

Opaque values can be stored, returned, and passed back to PHP functions.

Example:

```basic
CONNECTION@ = \DATABASE_CONNECT@()
RESULT% = \DATABASE_QUERY%(CONNECTION@, "SELECT 1")

DATA@ = \GET_COMPLEX_DATA@()
RESULT% = \PROCESS_DATA%(DATA@)
```

The `@` suffix on a PHP function call requests an opaque result.

### 9.1 Ownership and lifetime

The language front end represents opaque values through an abstract host-value handle. It must not expose Zend types.

The PHP adapter manages the corresponding zval.

The implementation must correctly handle:

- Reference counting
- zval copying
- Object identity
- PHP array copy-on-write semantics
- Variable overwrite and cleanup
- Exception paths
- End-of-execution cleanup
- Garbage collection integration

An opaque value is not synonymous with a PHP object. It can contain any PHP value.

## 10. PHP classes and methods

V1 does not provide direct PHP class, object, property, or method syntax.

PHP-side wrapper functions provide these operations.

For example, PHP can define:

```php
function database_connect(): object {
    return new DatabaseConnection();
}

function database_query(object $connection, string $sql): int {
    return $connection->query($sql);
}

function database_close(object $connection): void {
    $connection->close();
}
```

PASIC calls the wrappers:

```basic
CONNECTION@ = \DATABASE_CONNECT@()
ROWS% = \DATABASE_QUERY%(CONNECTION@, "SELECT * FROM users")
\DATABASE_CLOSE(CONNECTION@)
```

This keeps the PASIC language independent of PHP's object model while allowing access to PHP functionality.

Direct PHP object syntax can be considered for a later version.

## 11. PHP globals and superglobals

PHP global variables and superglobals are accessed through typed helper functions rather than direct variable references.

Examples:

```basic
NAME$ = GLOBAL$("name")
AGE% = GET%("age")
```

V1 provides the following helper families:

| Helper | Source |
|---|---|
| `GLOBAL$`, `GLOBAL%`, `GLOBAL#` | PHP global variables |
| `GET$`, `GET%`, `GET#` | `$_GET` |
| `POST$`, `POST%`, `POST#` | `$_POST` |
| `COOKIE$`, `COOKIE%`, `COOKIE#` | `$_COOKIE` |
| `SERVER$`, `SERVER%`, `SERVER#` | `$_SERVER` |
| `ENVIRON$`, `ENVIRON%`, `ENVIRON#` | Environment values |

`ENVIRON$()` retains the QuickBASIC-style function convention. The exact relationship between `$_ENV` and `getenv()` must be defined in the runtime specification.

An optional default value may be supplied:

```basic
NAME$ = GET$("name", "Anonymous")
AGE% = GET%("age", 18)
```

The implementation must distinguish between:

- A missing key
- A key whose value is null
- An empty string
- An array or object value

PHP Boolean values convert to integer `0` or `1`.

Unsupported conversions, including implicit conversion of PHP arrays or objects to strings, must raise runtime errors.

Opaque `@` values remain available when a PHP value must be preserved without conversion.

## 12. PASIC arrays

PASIC arrays are distinct from native PHP arrays.

They are homogeneous, typed, dimensioned arrays with numeric integer indices.

Arrays are declared using `DIM`:

```basic
DIM NUMBERS%(10)
DIM MATRIX#(5, 5)
DIM NAMES$(20)
```

There are no associative keys.

PASIC arrays must not be implicitly converted to or from native PHP arrays.

### 12.1 PasicArray implementation

The PHP extension provides a dedicated Zend class named `PasicArray`.

It is backed by shared underlying array storage and implements:

- `ArrayAccess`
- `Countable`
- `IteratorAggregate`
- Optionally `Stringable`

The implementation separates the language-level array representation from the PHP-visible wrapper.

PHP code can access individual offsets through `ArrayAccess`.

Multidimensional access uses explicit methods:

```php
$value = $array->get(2, 3);
$array->set(42, 2, 3);
```

PHP's `$array[2, 3]` syntax is not used for multidimensional indexing.

### 12.2 Array declarations and bounds

V1 supports:

- `DIM`
- Multidimensional arrays
- `OPTION BASE`
- `LBOUND`
- `UBOUND`

The default array base is zero, matching QuickBASIC.

```basic
OPTION BASE 0
DIM NUMBERS%(10)
```

This declares indices `0` through `10`.

With `OPTION BASE 1`:

```basic
OPTION BASE 1
DIM NUMBERS%(10)
```

The valid indices are `1` through `10`.

`OPTION BASE` is a program-level compile-time setting and must precede array declarations.

### 12.3 Later array features

The following are reserved for V2:

- `REDIM`
- `REDIM PRESERVE`
- `ERASE`

Array literal initialization using `{}` is not part of the design. Arrays are initialized through assignments and classic BASIC mechanisms such as `DATA` and `READ`.

## 13. DATA, READ, and RESTORE

V1 supports QuickBASIC-style `DATA`, `READ`, and `RESTORE`.

`DATA` statements define a compile-time constant data pool. They are not executable statements.

`READ` consumes values sequentially from a shared data cursor.

`RESTORE` resets the cursor to the beginning or to a specified label.

Example:

```basic
DATA "Alice", 25, "Bob", 31

READ NAME$, AGE%
READ NAME$, AGE%

RESTORE
READ NAME$, AGE%
```

Control-flow operations such as `GOTO`, `GOSUB`, and loops do not change the DATA cursor.

Only `RESTORE` changes its position.

## 14. Basic statements and control flow

V1 includes:

- `REM`
- Apostrophe comments
- Assignment
- Optional `LET`
- `PRINT`
- `INPUT`
- `END`
- `STOP`
- `IF`, `THEN`, `ELSE`
- `GOTO`
- `GOSUB`
- `RETURN`
- `FOR`, `NEXT`
- `DATA`
- `READ`
- `RESTORE`
- `CONST`
- `DIM`
- `OPTION BASE`
- `ON ERROR`
- `RESUME`
- `LOAD`

### 14.1 PRINT

`PRINT` writes formatted output.

Example:

```basic
PRINT "Hello, world!"
PRINT "Total: "; TOTAL#
```

PRINT formatting is implemented through a runtime helper.

### 14.2 INPUT

`INPUT` reads from standard input.

V1 supports CLI input. It is not intended as a general web-request input mechanism.

### 14.3 IF and branches

Both single-line and multiline IF forms are supported.

The compiler should use native Zend comparison and branch opcodes wherever possible.

### 14.4 GOTO

Labels are used as jump destinations.

Example:

```basic
START:
    PRINT "Running"
    GOTO START
```

The compiler resolves label destinations during compilation.

### 14.5 GOSUB and RETURN

`GOSUB` calls a BASIC-style subroutine and `RETURN` returns to the statement after the call.

This requires a PASIC return-address stack or equivalent execution state. The Zend VM's normal PHP function call stack does not itself implement BASIC GOSUB semantics.

### 14.6 FOR and NEXT

`FOR` and `NEXT` implement QuickBASIC-style counted loops.

The compiler should generate native Zend opcodes for arithmetic, comparisons, and branches wherever possible.

## 15. Error handling

V1 supports QuickBASIC-style `ON ERROR` handling.

Example:

```basic
ON ERROR GOTO ErrorHandler

RESULT# = 10 / 0

PRINT "Execution continues"
END

ErrorHandler:
PRINT "Error "; ERR%; ": "; ERR$
RESUME NEXT
```

Supported forms:

```basic
ON ERROR GOTO ErrorHandler
ON ERROR GOTO 0

RESUME
RESUME NEXT
RESUME ErrorHandler
```

The error variables are:

| Variable | Meaning |
|---|---|
| `ERR%` | Error number |
| `ERL%` | Source-location information |
| `ERR$` | Error description |

Because PASIC does not require numbered source lines, the precise meaning of `ERL%` must be defined. A physical source line number or statement-location identifier can provide the necessary location information.

Compile-time errors cannot be caught by `ON ERROR`.

Runtime errors transfer control to the active error handler. The implementation must prevent recursive error handling when an error occurs inside an active handler.

Zend exception handling must be coordinated with generated PASIC control flow and runtime state. Native Zend exception handling alone does not provide QuickBASIC `ON ERROR` semantics.

PHP exceptions raised during PHP function calls must preserve their original exception information when translated into PASIC runtime errors.

## 16. Loading source files

PASIC uses one unified `LOAD` statement for external source files.

Examples:

```basic
LOAD "library.php"
LOAD "common.bas"
```

The file extension determines how the file is processed:

- `.php` files use PHP's native include machinery.
- `.bas` files are parsed and compiled by PASIC.

Relative paths are resolved relative to the executing source file. Absolute paths are used directly.

PHP file loading should respect PHP's include behavior, including `include_path` where applicable.

The following details require explicit specification:

- Whether repeated loads execute repeatedly
- Whether a load-once mode is available
- Missing-file behavior
- How declarations and labels from loaded BASIC files are exposed
- The scope and lifetime of loaded program state

Loading PHP files executes PHP code with the privileges of the hosting process. PASIC is not a security sandbox.

## 17. Intrinsic functions

V1 provides a QuickBASIC-inspired set of intrinsic functions.

### Numeric functions

- `ABS`
- `INT`
- `FIX`
- `SGN`
- `SQR`
- `SIN`
- `COS`
- `TAN`
- `ATN`
- `RND`
- `RANDOMIZE`
- `CINT`
- `CLNG`
- `ROUND`

### String functions

- `LEN`
- `LEFT$`
- `RIGHT$`
- `MID$`
- `STR$`
- `VAL`
- `CHR$`
- `ASC`
- `INSTR`
- `SPACE$`

### Formatting and input functions

- `TAB`
- `SPC`
- `INKEY$`

### Array functions

- `LBOUND`
- `UBOUND`

Intrinsic function calls use the same type-suffix convention as other function calls.

There are no Boolean-returning intrinsic variants. Boolean-like results are represented as integers `0` or `1`.

## 18. PHP-visible PASIC functions

### 18.1 V1

V1 focuses on calling PHP functions from PASIC. PASIC functions are not yet required to be callable directly from PHP.

### 18.2 V2

V2 makes PASIC functions available to PHP as regular PHP function calls.

For example, a PASIC function:

```basic
FUNCTION CalculateTax#(amount#, rate#)
    CalculateTax# = amount# * rate# / 100
END FUNCTION
```

can be called from PHP:

```php
$tax = pasic_calculate_tax(1000.0, 19.0);
```

The PHP-facing function interface must provide:

- A defined naming convention between PASIC and PHP function names
- Registration or dynamic exposure of PASIC functions
- PHP-to-PASIC argument conversion
- PASIC-to-PHP return conversion
- Runtime error and exception translation
- Source-location information for failures
- Defined behavior for global variables and program state

PASIC names remain case-insensitive. PHP-facing names follow PHP's naming conventions.

The implementation must define how dynamically loaded PASIC functions become callable from PHP. PHP's function table normally registers functions at extension startup, while PASIC functions may only become known when a BASIC file is loaded. V2 therefore needs an explicit strategy for dynamic function registration or an equivalent PHP-callable dispatch mechanism.

The PHP-visible interface should behave like ordinary PHP functions from the caller's perspective.

### 18.3 Conversion rules

The same type system applies across both interoperability directions.

| PASIC type | PHP representation |
|---|---|
| `$` | PHP string |
| `%` | PHP integer |
| `#` | PHP float |
| `@` | Original opaque PHP value |
| Boolean-like result | PHP integer `0` or `1` |
| PASIC array | `PasicArray` object |

Conversion failures must produce clear errors rather than silently losing information.

## 19. Zend VM compilation strategy

The implementation should favor native Zend opcodes over runtime interpretation.

The compiler pipeline is:

1. Read PASIC source.
2. Tokenize the source.
3. Parse tokens into an AST.
4. Perform semantic analysis.
5. Produce PHP-independent IR.
6. Translate IR into Zend opcodes.
7. Resolve labels and jump targets.
8. Integrate generated code with PHP execution.

The compiler should not generate a separate PASIC bytecode format for execution.

The IR is an internal compiler representation, not an instruction set for a standalone virtual machine.

Operations requiring PASIC-specific runtime behavior are delegated to native extension helpers.

## 20. Runtime and memory management

The extension must manage PASIC runtime state and PHP values safely.

Runtime state includes:

- Variables
- Constants
- Array storage
- DATA cursor
- GOSUB return-address stack
- Error-handler state
- Source-location information
- Loaded-file information
- Opaque PHP values

State must be scoped and cleaned up consistently.

The implementation must account for PHP request lifecycle, exceptions, early termination, nested calls, and garbage collection.

Any runtime helper called by generated Zend opcodes must have a well-defined contract for argument ownership, return values, and error propagation.

## 21. Original implementation and migration

The original PASIC project is a small PHP 5 extension and proof of concept.

It demonstrates several useful concepts:

- Native extension registration
- Recognition of `.bas` files
- Integration with PHP compilation
- Basic source parsing
- Zend opcode generation
- Label and jump resolution

However, the original implementation has significant limitations:

- PHP 5-specific APIs
- Global compiler-hook replacement
- Fixed-size source buffers
- Tokenization based on `strtok`
- Numeric line-number assumptions
- A very small grammar
- No robust AST or intermediate representation
- Direct opcode generation without a sufficiently separated backend
- Limited error handling

The new implementation must target PHP 8 and use a more structured compiler architecture.

The original source should be treated as a reference for behavior and historical implementation choices, not as an architecture to preserve unchanged.

## 22. Version roadmap

### V1 — Core language and PHP interoperability

- PHP 8 native extension
- PHP-independent source reader, lexer, parser, AST, semantic analysis, and IR
- Zend opcode compilation backend
- Unnumbered BASIC source and labels
- Type suffixes `$`, `%`, `#`, and `@`
- No Boolean type
- Variables and constants
- BASIC function definitions and calls
- PHP function calls from PASIC
- PHP constant imports
- Opaque PHP values backed by zvals
- PHP globals and superglobal helpers
- `PasicArray`
- `DIM`, multidimensional arrays, `OPTION BASE`, `LBOUND`, `UBOUND`
- `PRINT`, `INPUT`, `END`, `STOP`
- `IF`, `GOTO`, `GOSUB`, `RETURN`
- `FOR`, `NEXT`
- `DATA`, `READ`, `RESTORE`
- `ON ERROR`, `RESUME`, `RESUME NEXT`
- `LOAD` for PHP and PASIC files
- QuickBASIC-inspired intrinsic functions

### V2 — Extended interoperability and arrays

- PHP calls PASIC functions as regular PHP function calls
- PASIC function registration or dynamic dispatch strategy
- PHP-to-PASIC argument conversion
- PASIC-to-PHP return conversion
- PHP exception integration
- `REDIM`
- `REDIM PRESERVE`
- `ERASE`
- Further PHP integration improvements

## 23. Design constraints and open decisions

The following areas require explicit specification before implementation:

1. Exact PHP 8 minor-version support and Zend compilation compatibility.
2. The compiler integration strategy for loading `.bas` files.
3. The lifetime and scope of PASIC variables and program state.
4. The precise semantics of `LOAD`, including repeated loads and load-once behavior.
5. The source-location meaning of `ERL%` without mandatory line numbers.
6. The exact source of `ENVIRON$` values.
7. The PHP-visible naming and registration strategy for V2 PASIC functions.
8. Whether PHP calls to PASIC functions share state with an already loaded PASIC program or create an independent execution context.
9. The exact conversion and error rules for PHP-to-PASIC calls.
10. The runtime representation and ownership rules for PASIC arrays and opaque zvals.

These decisions should be documented before their respective features are finalized.