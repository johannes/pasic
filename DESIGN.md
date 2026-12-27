# PASIC — Language, Extension, and Implementation Design

This document is the single design reference for PASIC. It covers the language (the BASIC dialect), the PHP extension architecture, and the implementation decisions for the C++ code base.

> **Development note:** Consult this document before major design or implementation decisions. Where older notes or code comments disagree with it, this document wins.

## 1. Project overview

PASIC (PHP Advanced BASIC Interpreter / Compiler) is a BASIC dialect implemented as a native PHP 8 extension.

Its primary language reference is QuickBASIC 4.5 (and QBasic 1.1, its subset), adapted for integration with PHP. PASIC compiles BASIC source code into Zend opcodes so that the Zend VM executes PASIC programs. The Zend VM is the primary backend; the compiler is structured so that further backends can be added (see section 3.3).

PASIC programs run in any environment PHP runs in — CLI and web SAPIs alike. The language therefore covers QuickBASIC's general-purpose core and leaves out features that only make sense on a DOS text console or VGA screen (see section 14.8).

The project has two interoperability directions:

- PASIC programs can call PHP functions.
- Starting with V2, PHP programs can call exported PASIC functions as regular PHP function calls.

The design prioritizes native Zend VM execution, a PHP-independent language front end, and a clearly isolated PHP integration layer.

Multiple BASIC files can be used within one PHP request, sharing a runtime and interoperating with PHP strings and values.

The original PASIC implementation is a useful proof of concept and historical reference, but the new implementation targets PHP 8 rather than PHP 5.

## 2. Architectural principles

The Zend VM is the primary execution engine. In the PHP extension, PASIC code is executed as Zend opcodes, not by a separate interpreter or PASIC bytecode VM.

The architecture consists of four main parts:

1. **Language front end:** Reads and processes PASIC source independently of PHP and of any backend.
2. **Backends:** Translate the backend-independent IR into an executable form. The Zend opcode backend is the primary backend.
3. **PASIC runtime library:** Backend-independent implementations of PASIC semantics that do not map onto plain operations (PRINT formatting, DATA, arrays, string intrinsics, error state). It talks to the outside world only through a host interface (section 20.1).
4. **PHP extension integration:** Provides PHP interoperability, the PHP host implementation, value management, and extension registration.

The language front end and the runtime library must not depend on PHP or Zend types and APIs.

Further principles:

- **Unified statement registry:** All statements — core, extension, or future plugin — are equal and are enabled or disabled through runtime registration (see section 3.2). No statement is special-cased or privileged in the parser.
- **Extensible at runtime:** Feature flags, statement bans, and dialect control are managed by altering the registry, not by hard-coding them at compile time.
- **Separation of build targets:** The PHP-independent front end can be built and tested as a standalone CLI tool. Zend-specific code lives only in the Zend backend and the extension build.
- **Environment-neutral language:** Every V1 statement must have sensible behavior on both CLI and web SAPIs. Input and output go through abstract streams, never through a console or screen model.
- **Zero-copy and efficient:** The lexer and parser work on `std::string_view`; strings are copied into Zend values only when needed at runtime.
- **Safe and modern:** Memory-safe AST, exception-free parsing, RAII, and `std::expected` for errors.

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

#### Lexer

- Tokenizes input into identifiers, keywords, numbers, strings, operators, colons, EOL, and EOF.
- Uses `std::string_view` for zero-copy references into the source buffer.
- Supports lookahead (`peekToken`).
- Is exception-free and returns `std::expected<Token, std::string>`.

#### Parser

- Handwritten recursive-descent parser.
- Builds AST nodes for statements and expressions.
- Is exception-free and uses `std::expected<StmtPtr, std::string>` for error propagation.
- Consults the statement registry for matching handlers; statements are not matched via static branches.
- Block statements (for example `FOR` … `NEXT`, multiline `IF`) accumulate their body until the matching terminator, handling nesting.

#### AST

- A statement node type per statement kind (`PRINT`, `GOTO`, label, `FOR`, `IF`, …).
- Expression nodes for literals, variables, unary and binary operations, and function calls (PASIC, intrinsic, and PHP).
- Child nodes are owned through `std::unique_ptr`.
- String literals and identifiers are held as `std::string_view` into the source until semantic analysis or code generation needs owned copies. The source buffer must therefore outlive the AST.

### 3.2 Statement registry

Every keyword statement — core (`PRINT`, `GOTO`, `IF`, …) and any extension — is described and activated through a registry of `StatementType` entries. Only assignment, implicit `SUB` calls, labels, comments, and PHP call statements are recognized without a keyword. A `StatementType` combines:

- The keyword that starts the statement
- Parser logic, which builds the AST node (it receives the parser, with its token, expression, and block-parsing API)
- Further words the statement reserves (for example `THEN`, `TO`, `STEP`); the union over all registered types, plus the operator words, is the reserved-word set
- Semantic-analysis hook (to be added with semantic analysis)
- Lowering hook from AST to IR (to be added with the IR)

AST nodes print themselves for the CLI dump and the golden tests, so a module adding a statement also adds its node type.

Block statements use a shared block parser: a statement parses its body until one of its terminators (for example `NEXT`, or `ELSEIF`/`ELSE`/`END IF`) starts a statement. Terminators that appear outside their block are registered as statement types that report "X without Y". When a block runs into the terminator of an enclosing block, the parser reports the unclosed inner block and unwinds to the enclosing one without losing its place.

The parser reports errors through `std::expected`. After an error it skips to the next line and continues, so one run reports all independent errors.

Statement types lower to IR, never directly to Zend opcodes, so each statement works on every backend that supports the IR operations it uses.

The registry controls which statements are available, enabling:

- Feature toggling and selective inclusion, for compatibility or policy reasons
- Adding, removing, or replacing statements as modules
- Minimal or customized dialects

A statement can declare required capabilities (for example "PHP host"). Semantic analysis rejects it with a compile error when the selected backend or host lacks them.

The registry restricts the *language*; it is not a security boundary. PASIC is not a sandbox (see section 16).

### 3.3 Backends

A backend consumes the IR and the program's symbol information and produces an executable form. Backends share the front end, the IR, and the runtime library; they differ only in code generation and in which host they run against.

Each backend declares its capabilities (for example: PHP host available, opaque `@` values, PHP function calls, superglobals). The front end checks programs against them.

Planned backends:

| Backend | Status | Purpose |
|---|---|---|
| Zend opcodes | Primary, V1 | Production execution inside PHP |
| IR interpreter | Secondary | Reference semantics and testing of the front end and runtime library without PHP; runs in the standalone CLI tool |

The IR interpreter is a test and reference tool, not a production execution path. It has no PHP host, so PHP interop features (`\` calls, `@` values, superglobal helpers, `LOAD "*.php"`) are unavailable there.

The IR must stay backend-neutral: no Zend opcode numbers, zval layouts, or other backend details may leak into it.

### 3.4 Zend backend

The Zend backend translates the IR into Zend opcodes.

Native Zend opcodes should be used wherever practical, including:

- Arithmetic
- Comparisons
- Conditional branches
- Variable operations
- Function calls
- Return operations
- Basic control flow

Calls into the runtime library (through thin Zend-side wrappers) should be reserved for operations that need PASIC-specific behavior or PHP integration, including:

- PRINT formatting
- INPUT
- PASIC arrays
- DATA, READ, and RESTORE
- Opaque PHP values
- Superglobal access
- Error handling
- Other operations that cannot be represented cleanly with native opcodes

The backend must isolate PHP-version-specific opcode generation and compiler interfaces behind a compatibility layer. Zend opcode-generation internals and APIs can change between PHP versions. The implementation must not depend unnecessarily on private structures or hard-coded opcode layouts.

### 3.5 Extension integration

The native extension is responsible for:

- Recognizing and loading PASIC source files
- Integrating PASIC compilation with PHP
- Managing Zend values and references
- Providing runtime helper functions
- Registering PHP-visible PASIC classes and functions
- Translating errors between PASIC and PHP
- Managing execution and memory lifetimes

Source input from PHP (`zend_string`) can be lexed directly through a `std::string_view` over `ZSTR_VAL`/`ZSTR_LEN`, without copying. Values are copied into `zend_string` or `zval` only when they are stored as runtime values.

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

Lexical rules:

- Names start with a letter, followed by letters, digits, `.`, and `_`, plus an optional type suffix. `_` is a PASIC addition (QuickBASIC does not allow it), needed for PHP names such as `\PHP_INT_MAX`.
- Statements are separated by newlines or `:`.
- A `_` at the end of a line continues the statement on the next line.
- `REM` and `'` start comments that run to the end of the line.
- `?` is shorthand for `PRINT`.
- An alphanumeric label is a name followed by `:` at the start of a line. A line number at the start of a line is also a label.
- String literals cannot span lines and have no escape sequences, as in QuickBASIC; use `CHR$(34)` for a quote.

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

There is no Boolean type or Boolean suffix. As in QuickBASIC, comparisons yield integer `-1` for true and `0` for false, and any non-zero value counts as true in conditions.

`-1` (all bits set) is required because `NOT`, `AND`, `OR`, `XOR`, `EQV`, and `IMP` are bitwise operators, as in QuickBASIC. With `1` as true, `NOT (A = B)` would be `-2` — non-zero, and therefore true — whatever the comparison's result.

Single-precision `!` is not supported.

PASIC integer values use the native PHP integer size, not QuickBASIC's historical 16-bit integer representation. QuickBASIC's `LONG` suffix `&` is accepted as an alias for `%`, so existing QuickBASIC code keeps working.

`LET` is optional.

### 5.1 Literals and operators

Numeric literals include decimal, floating-point with optional exponent (`1.5E3`, `2D-4`), hexadecimal `&H1F`, and octal `&O17`.

Operators, by QuickBASIC precedence (highest first):

1. `^`
2. Unary `-`
3. `*`, `/`
4. `\` (integer division)
5. `MOD`
6. `+`, `-` (`+` also concatenates strings)
7. `=`, `<>`, `<`, `<=`, `>`, `>=`
8. `NOT`
9. `AND`
10. `OR`
11. `XOR`
12. `EQV`
13. `IMP`

`\` is also the prefix of PHP calls and constants (sections 6.2 and 8). The parser tells them apart by position: in operand position, `\` followed by an identifier is a PHP name; in operator position it is integer division. `A \ B` divides; `A = \STRLEN%(B$)` calls PHP.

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

`DEFINT`, `DEFDBL`, and `DEFSTR` (for example `DEFINT A-Z`) change the default type of unsuffixed names by first letter, as in QuickBASIC. They are module-level compile-time settings. `DEFSNG` maps to double; `DEFLNG` maps to integer.

### 6.1 Scope

Following QuickBASIC:

- Variables used in module-level code are module-level variables.
- Variables inside a `SUB` or `FUNCTION` are local to that procedure unless the module declares them with `DIM SHARED`, or the procedure lists them with `SHARED`.
- `STATIC` keeps a procedure's local values between calls.

Unlike QuickBASIC, variables are not implicitly shared between separately loaded `.bas` files. How `LOAD` exposes names across files is specified in section 16.

### 6.2 Importing PHP constants

PHP constants are imported explicitly:

```basic
CONST PHP_INT_MAX = \PHP_INT_MAX
CONST PHP_VERSION$ = \PHP_VERSION
CONST DIRECTORY_SEPARATOR$ = \DIRECTORY_SEPARATOR
```

The PHP constant expression must be fully qualified.

Once imported, the alias is an immutable PASIC constant. PHP constants cannot be referenced directly elsewhere in PASIC source.

The PHP integration layer resolves imported constants during compilation, preparation, or execution, according to the implementation's loading model.

## 7. Procedures: FUNCTION and SUB

PASIC supports QuickBASIC's two procedure kinds: `FUNCTION`, which returns a value, and `SUB`, which does not.

The return type is specified by the function name suffix.

Example:

```basic
FUNCTION CalculateTax#(amount#, rate#)
    CalculateTax# = amount# * rate# / 100
END FUNCTION

SUB Greet(name$)
    PRINT "Hello, "; name$
END SUB

TAX# = CalculateTax#(1000, 19)
CALL Greet("World")
Greet "World"
```

Rules:

- Procedure names are case-insensitive. The function-call suffix specifies the expected return type.
- `SUB`s are invoked with `CALL Name(args)` or with the QuickBASIC shorthand `Name args`.
- `EXIT FUNCTION` and `EXIT SUB` leave the procedure early.
- `STATIC` after the parameter list (`SUB Count STATIC`) makes all locals static.
- Recursion is supported.
- Array parameters are written `name()`, for example `SUB Fill(a%())`.
- `DECLARE SUB`/`DECLARE FUNCTION` lines, which the QuickBASIC IDE inserts automatically, are accepted and checked against the definitions. They are not required, because the compiler sees the whole module.

**Argument passing:** As in QuickBASIC, arguments are passed by reference when the argument is a variable, array element, or whole array. Any other expression is passed by value as a temporary, so a variable wrapped in parentheses, `(X%)`, is passed by value. `BYVAL` is not supported (in QuickBASIC it only applies to non-BASIC procedures).

`DEF FN` single-line functions are a legacy feature and are not supported. `FUNCTION` replaces them.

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
- PHP Booleans map to integer `-1` (true) or `0` (false), so that `NOT` and the other logical operators behave correctly on the result.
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

PHP Boolean values convert to integer `-1` (true) or `0` (false).

Unsupported conversions, including implicit conversion of PHP arrays or objects to strings, must raise runtime errors.

Opaque `@` values remain available when a PHP value must be preserved without conversion.

## 12. PASIC arrays

PASIC arrays are distinct from native PHP arrays.

They are homogeneous, typed, dimensioned arrays with numeric integer indices. Each array carries its dimension metadata (number of dimensions and the bounds of each).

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

Implementation: all `DATA` statements are flattened into a single data table with a data pointer (cursor). `RESTORE label` requires a mapping from labels to offsets in that table. How DATA tables from multiple loaded `.bas` files combine is part of the `LOAD` specification (section 16).

## 14. Statements and control flow

Selection criteria for the statement set:

1. Cover the general-purpose core of QuickBASIC 4.5 / QBasic, so that typical non-graphical QuickBASIC programs compile with little or no change.
2. Every statement must behave sensibly on both CLI and web SAPIs. Output and input go through the host's output and input streams (section 20.1). There is no screen, cursor, color, or keyboard model.
3. Every statement must be implementable on top of the backend-neutral IR plus the runtime library, without hardware or DOS emulation.

### 14.1 V1 statement set

| Group | Statements |
|---|---|
| Comments | `REM`, `'` |
| Declarations | `CONST`, `DIM`, `DIM SHARED`, `SHARED`, `STATIC`, `OPTION BASE`, `DEFINT`/`DEFDBL`/`DEFSTR` (plus `DEFLNG`, `DEFSNG` as aliases), `DECLARE` |
| Assignment | `LET` (optional), `SWAP`, `MID$` statement form (`MID$(A$, 2, 3) = "xyz"`) |
| Selection | Single-line `IF … THEN … ELSE`; block `IF` / `ELSEIF` / `ELSE` / `END IF`; `SELECT CASE` with `CASE x`, `CASE a TO b`, `CASE IS < x`, `CASE ELSE`, `END SELECT` |
| Loops | `FOR … TO … STEP` / `NEXT`; `WHILE` / `WEND`; `DO [WHILE|UNTIL]` / `LOOP [WHILE|UNTIL]`; `EXIT FOR`, `EXIT DO` |
| Jumps | `GOTO`, `GOSUB` / `RETURN`, `ON n GOTO`, `ON n GOSUB` |
| Procedures | `SUB` / `END SUB`, `FUNCTION` / `END FUNCTION`, `CALL`, `EXIT SUB`, `EXIT FUNCTION` (section 7) |
| Data | `DATA`, `READ`, `RESTORE` (section 13) |
| Output | `PRINT` (with `;`, `,`, `TAB`, `SPC`), `PRINT USING`, `WRITE` |
| Input | `INPUT`, `LINE INPUT` |
| Errors | `ON ERROR GOTO`, `RESUME`, `ERROR n` (section 15) |
| Program | `END`, `STOP`, `SYSTEM` (alias for `END`), `RANDOMIZE` |
| PASIC extensions | `LOAD` (section 16), PHP calls as statements (section 8) |

Line labels may be alphanumeric (`Start:`) or, for compatibility, plain line numbers (`100 PRINT "x"`). A line number is a label.

### 14.2 V2 statement set

- `TYPE … END TYPE` user-defined record types, with `DIM x AS type` and the `AS INTEGER`/`AS DOUBLE`/`AS STRING` declaration syntax
- `REDIM`, `REDIM PRESERVE`, `ERASE`
- File I/O on PHP streams: `OPEN … FOR INPUT|OUTPUT|APPEND|BINARY AS #n`, `CLOSE`, `PRINT #`, `WRITE #`, `INPUT #`, `LINE INPUT #`, `GET`/`PUT` (binary), with `EOF`, `LOF`, `FREEFILE`. Files map onto PHP streams, so `php://output`, `php://input`, and stream wrappers work, and `open_basedir` is respected.
- `ON ERROR RESUME NEXT` and `ON LOCAL ERROR GOTO` (QuickBASIC 7 PDS / VB-DOS extensions)

### 14.3 PRINT and WRITE

`PRINT` writes to the host output stream. QuickBASIC formatting rules apply: `;` joins items, `,` advances to the next 14-column print zone, a trailing `;` or `,` suppresses the newline, and positive numbers print with a leading space.

`TAB(n)` and `SPC(n)` use the column position that the runtime tracks for the output stream. In web output this produces plain spaces, which is correct for text and `<pre>` output.

`PRINT USING` formats according to QuickBASIC format strings (`#`, `.`, `,`, `+`, `-`, `$$`, `**`, `^^^^`, `!`, `&`, `\ \`).

`WRITE` prints comma-separated values with strings quoted — the format `INPUT` and `INPUT #` read back.

All formatting lives in the runtime library, so it is identical on every backend.

### 14.4 INPUT and LINE INPUT

`INPUT` and `LINE INPUT` read from the host input stream.

- CLI host: standard input. The prompt goes to the output stream, as in QuickBASIC. An invalid numeric entry re-prompts with `Redo from start`.
- Web host: the input stream is empty by default, and reading at end of stream raises error 62 (`Input past end of file`). An embedding application can supply an input stream (for example the request body) through the host API.

### 14.5 IF, SELECT CASE, and branches

Both single-line and block `IF` forms are supported. `SELECT CASE` supports numeric and string selectors.

Backends should use native comparison and branch operations — on Zend, native opcodes — wherever possible.

### 14.6 GOTO and labels

Labels are jump destinations.

```basic
START:
    PRINT "Running"
    GOTO START
```

The compiler resolves label destinations during compilation. `GOTO` cannot jump into or out of a `SUB` or `FUNCTION`.

### 14.7 GOSUB and RETURN

`GOSUB` calls a BASIC-style subroutine within the same procedure or module level, and `RETURN` returns to the statement after the call. `RETURN label` is not supported.

This requires a PASIC return-address stack or equivalent execution state. On Zend it can be lowered to a jump plus a computed return through a per-frame return stack. The PHP function call stack does not itself implement GOSUB semantics.

`FOR`/`NEXT`, `DO`/`LOOP`, and the other loops lower to native compare-and-branch code.

### 14.8 Deliberately excluded QuickBASIC features

These are tied to the DOS console, VGA hardware, or the DOS process model. On a web SAPI they have no sensible meaning, and on CLI they would require terminal emulation:

| Feature | Reason / replacement |
|---|---|
| `CLS`, `LOCATE`, `COLOR`, `WIDTH`, `CSRLIN`, `POS(0)` | Screen and cursor model |
| `SCREEN`, `PSET`, `PRESET`, `LINE` (graphics), `CIRCLE`, `DRAW`, `PAINT`, `PALETTE`, `VIEW`, `WINDOW`, `PCOPY`, `GET`/`PUT` (graphics) | VGA graphics |
| `BEEP`, `SOUND`, `PLAY` | PC speaker |
| `INKEY$`, `KEY`, `ON KEY`, `ON TIMER`, `ON PLAY`, `ON PEN`, `ON STRIG`, `ON COM` | Keyboard and hardware event trapping |
| `LPRINT`, `LPOS` | Printer — use `PRINT` or files |
| `PEEK`, `POKE`, `DEF SEG`, `VARPTR`, `VARSEG`, `SADD`, `BLOAD`, `BSAVE`, `INP`, `OUT`, `WAIT`, `CALL ABSOLUTE`, `CALL INTERRUPT` | Memory and hardware access |
| `SHELL`, `CHAIN`, `COMMON`, `RUN` | DOS process model — use `LOAD`, or PHP functions such as `\PROC_OPEN` |
| `DEF FN` | Legacy; use `FUNCTION` |
| `SLEEP` | Blocks a web worker; use `\USLEEP` explicitly if needed |

A host could provide some of these later as a registry module (for example a terminal module for the CLI host). They are not part of the core language.

## 15. Error handling

### 15.1 BASIC runtime errors

PASIC uses QuickBASIC's `ON ERROR GOTO`. QuickBASIC 4.5 and QBasic have no `ON ERROR GOSUB`: the `ON … GOSUB` form only exists for event trapping (`ON TIMER GOSUB`, `ON KEY GOSUB`), which PASIC leaves out. With `ON ERROR GOTO`, the handler ends with `RESUME`, which returns to the failing statement, the statement after it, or a label, and clears the error state. That makes `RESUME` the "return" of an error handler.

Example:

```basic
ON ERROR GOTO ErrorHandler

RESULT# = 10 / 0

PRINT "Execution continues"
END

ErrorHandler:
PRINT "Error "; ERR; ": "; ERR$
RESUME NEXT
```

Supported forms:

```basic
ON ERROR GOTO ErrorHandler   ' install handler
ON ERROR GOTO 0              ' disable handler; inside a handler, re-raise the current error

RESUME                       ' retry the failing statement
RESUME NEXT                  ' continue after the failing statement
RESUME label                 ' continue at label

ERROR 53                     ' raise a runtime error
```

As in QuickBASIC:

- The handler label must be in module-level code.
- An error inside a `SUB` or `FUNCTION` without its own handling unwinds to the module's active handler. `RESUME NEXT` then continues after the statement that was executing at module level.
- Leaving a handler without `RESUME` (falling into `END`, `END SUB`, or `END FUNCTION` while an error is active) raises error 19 (`No RESUME`). `RESUME` with no active error raises error 20 (`RESUME without error`).

Error functions:

| Function | Meaning |
|---|---|
| `ERR` | Error number. QuickBASIC error numbers are used where one applies (6 overflow, 9 subscript out of range, 11 division by zero, 13 type mismatch, 62 input past end, …). |
| `ERL` | Source line of the failing statement. With unnumbered source this is the physical line number in the `.bas` file. |
| `ERR$` | PASIC extension: error description, including the PHP exception message for PHP-originated errors. |

`ERR%` and `ERL%` are accepted as suffixed spellings.

PHP exceptions thrown by PHP functions called from PASIC become PASIC runtime error 255 (`PHP exception`). The original exception object stays available to the extension and is chained as the previous exception if the error ends the program.

The runtime stores the active handler, the current error (number, location, description), the resume locations, and an in-handler flag. An error raised while the handler runs is not trapped again; it ends the program, as in QuickBASIC.

Zend exception handling must be coordinated with generated PASIC control flow and runtime state. Native Zend exception handling alone does not provide `ON ERROR` semantics.

Unhandled BASIC runtime errors propagate to PHP as a `PasicError` exception (subclass of `Error`) carrying the error number, source file, and line.

### 15.2 Compile-time errors

Compile-time errors cannot be caught by `ON ERROR`.

Lexing and parsing errors are returned as `std::expected` values with clear messages and source location; the front end does not throw C++ exceptions. The extension translates them into PHP compile errors.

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

V1 provides QuickBASIC's environment-neutral intrinsic functions. They are implemented in the runtime library, or lowered to native operations where the backend has an equivalent.

| Group | Functions |
|---|---|
| Numeric | `ABS`, `SGN`, `INT`, `FIX`, `CINT`, `CLNG`, `CDBL`, `CSNG` (returns double), `SQR`, `EXP`, `LOG`, `SIN`, `COS`, `TAN`, `ATN`, `RND` |
| Conversion | `STR$`, `VAL`, `HEX$`, `OCT$`, `CHR$`, `ASC` |
| String | `LEN`, `LEFT$`, `RIGHT$`, `MID$`, `INSTR`, `LCASE$`, `UCASE$`, `LTRIM$`, `RTRIM$`, `SPACE$`, `STRING$` |
| Output position | `TAB`, `SPC` (in `PRINT` only) |
| Date and time | `TIMER`, `DATE$`, `TIME$` (read-only; the statement forms that set the system clock are not supported) |
| Environment | `ENVIRON$`, `COMMAND$` (CLI arguments; empty on web) |
| Arrays | `LBOUND`, `UBOUND` |
| Errors | `ERR`, `ERL`, `ERR$` (section 15) |
| Files (V2) | `EOF`, `LOF`, `FREEFILE` |

Intrinsics have QuickBASIC's fixed result types (`LEN` returns an integer, `LEFT$` a string, and so on). The `$` on string intrinsics is part of the name, as in QuickBASIC.

`RANDOMIZE` is a statement (section 14.1), not a function. `RANDOMIZE TIMER` is the usual idiom.

`INKEY$` is excluded (section 14.8). `ROUND` is not a QuickBASIC function and is not an intrinsic; use `\ROUND#(x, n)`.

Strings are byte strings, like PHP strings. `LEN`, `MID$`, `ASC`, and `CHR$` work on bytes, which matches QuickBASIC behavior and PHP's native string functions. Multibyte-aware operations are available through PHP functions such as `\MB_SUBSTR$`.

Comparisons and logical intrinsics return `-1` for true and `0` for false (section 5).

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
| Boolean-like result | PHP integer `-1` or `0` (PASIC has no Boolean type; PHP code should test for truthiness, not `=== 1`) |
| PASIC array | `PasicArray` object |

Conversion failures must produce clear errors rather than silently losing information.

## 19. Compilation strategy

The compiler pipeline is:

1. Read PASIC source.
2. Tokenize the source.
3. Parse tokens into an AST.
4. Perform semantic analysis, including checks against the selected backend's capabilities.
5. Produce backend-independent IR.
6. Hand the IR to the selected backend.

For the Zend backend, the remaining steps are:

7. Translate IR into Zend opcodes.
8. Resolve labels and jump targets.
9. Integrate generated code with PHP execution.

On Zend, the implementation should favor native opcodes over calls into the runtime library. It does not generate a separate PASIC bytecode format.

The IR is an internal compiler representation. The IR interpreter (section 3.3) executes it for testing only; it is not a production VM.

Operations requiring PASIC-specific runtime behavior are delegated to the runtime library.

## 20. Runtime and memory management

### 20.1 Host interface

The runtime library reaches the environment only through a host interface. That keeps statements independent of CLI vs. web and of the backend:

| Host service | CLI host (PHP) | Web host (PHP) | Test host (IR interpreter) |
|---|---|---|---|
| Output stream (`PRINT`, `WRITE`) | PHP output layer (stdout) | PHP output layer (response body, output buffering applies) | Captured buffer |
| Input stream (`INPUT`, `LINE INPUT`) | stdin | Empty unless supplied by the embedder | Scripted input |
| Environment (`ENVIRON$`, `COMMAND$`) | `getenv()`, `$argv` | `getenv()`, empty | Fixed map |
| Clock and random (`TIMER`, `DATE$`, `RND`) | System | System | Deterministic, for tests |
| PHP interop (`\` calls, `@`, superglobals, `LOAD "*.php"`) | Available | Available | Not available |

Output goes through PHP's output layer, not directly to file descriptors, so output buffering, `ob_*`, and SAPI handling work as for PHP code.

### 20.2 Runtime state

The extension must manage PASIC runtime state and PHP values safely.

There is one PASIC runtime per PHP request. It isolates requests from each other and lets multiple BASIC files loaded in the same request interact in one environment.

Runtime state includes:

- Variables (symbol table)
- Constants
- Array storage, with dimension metadata
- DATA table and DATA cursor
- Procedure table for PASIC `FUNCTION`s and `SUB`s, including `STATIC` storage
- Label table for `GOTO`, `GOSUB`, and `RESTORE`
- GOSUB return-address stack
- Error-handler state (active handler, last error, resume location)
- Source-location information (current statement)
- Output column (for `,`, `TAB`, `SPC`) and input stream state
- Loaded-file information
- Opaque PHP values

State must be scoped and cleaned up consistently, using RAII for C++-owned structures.

The implementation must account for PHP request lifecycle, exceptions, early termination, nested calls, and garbage collection.

Any runtime-library entry point called by generated code must have a well-defined contract for argument ownership, return values, and error propagation.

## 21. Implementation conventions

### 21.1 Language and libraries

The code base is modern C++23. It relies on:

- `std::string_view` for zero-copy string slices
- `std::expected` for error handling without exceptions in the front end
- `std::unique_ptr` for AST ownership
- `std::variant` for token and AST node alternatives where appropriate
- RAII for runtime structures

### 21.2 Code organization

Everything lives under the `pasic` namespace. The PHP-independent front end (lexer, parser, AST, expressions, semantic analysis, IR) and the runtime library are kept apart from the backends and the extension code. Current layout:

| Directory | Namespace | Contents |
|---|---|---|
| `src/common/` | `pasic` | Source locations, diagnostics, `Result` and `PASIC_TRY` |
| `src/lexer/` | `pasic::lexer` | Tokens and lexer |
| `src/ast/` | `pasic::ast` | AST nodes and the AST printer |
| `src/parser/` | `pasic::parser` | Parser core, statement registry, core statements |
| `src/ir/` | `pasic::ir` | IR, AST-to-IR lowering (with the semantic checks implemented so far), front-end pipeline |
| `src/runtime/` | `pasic::runtime` | Runtime library: number formatting, `CINT`, PRINT state, `OutputSink` host interface |
| `src/zend/` | `pasic::zend_backend` | PHP extension: compile hook, Zend backend (IR to op_array), PHP host for the runtime library |
| `tests/` | — | Golden tests (`lexer/`, `parser/`) and unit tests (`unit/`) |

The front end, IR, and runtime library build as the static library `pasic_frontend`. When `php-config` is found, the PHP extension builds as `build/src/pasic.so`. Zend-specific code goes in its own namespace and directory, so that the front end can be built without PHP headers.

### 21.3 Build and development

- All development and builds run in a C++23/Clang container (see `Dockerfile`), with build and test commands invoked from the host through a single volume mount (`build.sh`).
- CMake with Ninja is the build toolchain, for reproducible builds.
- `make image` builds the container; `make build` (or `make test`) builds and runs all tests in it, as the calling user.
- A standalone CLI tool (`src/main.cpp`): `pasic --tokens file.bas` dumps tokens, `pasic --ast file.bas` dumps the AST, and once the IR interpreter exists it will run programs against the test host. This tests the front end and runtime library without PHP.
- Golden tests: each `tests/<suite>/<name>.bas` has a `<name>.expected` file holding the tool's output and exit code. After an intended change, run `make update-golden` and review the diff before committing.

## 22. Original implementation and migration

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

## 23. Version roadmap

### V1 — Core language and PHP interoperability

- PHP 8 native extension
- Backend-independent source reader, lexer, parser, AST, semantic analysis, and IR
- Runtime library behind a host interface (CLI and web hosts)
- Zend opcode backend (primary)
- IR interpreter backend with test host, for front-end and runtime testing
- Unnumbered source with alphanumeric labels; line numbers accepted as labels
- Type suffixes `$`, `%` (`&` alias), `#`, and `@`; `DEFINT`/`DEFDBL`/`DEFSTR`
- No Boolean type; true is `-1`; bitwise logical operators
- Variables, constants, `DIM SHARED`, `SHARED`, `STATIC`
- `FUNCTION` and `SUB` with by-reference argument passing, `CALL`, `DECLARE`
- PHP function calls and PHP constant imports
- Opaque PHP values backed by zvals
- PHP globals and superglobal helpers
- `PasicArray`
- `DIM`, multidimensional arrays, `OPTION BASE`, `LBOUND`, `UBOUND`
- Block `IF`/`ELSEIF`, `SELECT CASE`, `FOR`, `WHILE`, `DO`/`LOOP`, `EXIT`
- `GOTO`, `GOSUB`/`RETURN`, `ON n GOTO`/`GOSUB`
- `PRINT`, `PRINT USING`, `WRITE`, `INPUT`, `LINE INPUT`
- `DATA`, `READ`, `RESTORE`, `SWAP`, `RANDOMIZE`, `END`, `STOP`, `SYSTEM`
- `ON ERROR GOTO`, `RESUME` (all forms), `ERROR`, `ERR`, `ERL`, `ERR$`
- `LOAD` for PHP and PASIC files
- Environment-neutral QuickBASIC intrinsic functions (section 17)

### V2 — Extended interoperability, records, files

- PHP calls PASIC functions as regular PHP function calls
- PASIC function registration or dynamic dispatch strategy
- PHP-to-PASIC argument conversion and PASIC-to-PHP return conversion
- PHP exception integration
- `TYPE … END TYPE` and `AS type` declarations
- `REDIM`, `REDIM PRESERVE`, `ERASE`
- File I/O on PHP streams (`OPEN`, `CLOSE`, `PRINT #`, `INPUT #`, …)
- `ON ERROR RESUME NEXT`, `ON LOCAL ERROR`
- Further PHP integration improvements

### Later / optional

- Additional backends
- Optional host modules for terminal features (section 14.8), CLI only

## 24. Design constraints and open decisions

The following areas require explicit specification before implementation:

1. Exact PHP 8 minor-version support and Zend compilation compatibility. *Current state:* PHP 8.4 only (enforced at build time). Version-specific opcode details are confined to `src/zend/zend_backend.cpp`, which becomes the compatibility layer when more versions are supported.
2. The compiler integration strategy for loading `.bas` files. *Current state:* the extension wraps `zend_compile_file` and compiles files ending in `.bas`, passing everything else to the previous handler. So `php prog.bas`, `include`, `require`, and `*_once` work. The hook is chained, not replaced: opcache wraps it, caches PASIC op_arrays like PHP ones, and the JIT compiles them. Compile errors are thrown as `ParseError` carrying the `.bas` file and line.
3. The lifetime and scope of PASIC variables and program state across requests (none persists, by default) and across loaded files. *Current state:* module-level variables compile to compiled variables (CVs) of the file's op_array. They are therefore visible as PHP variables of the including scope (for example `${'COUNT%'}`), and a top-level `.bas` file's variables are PHP globals. This needs a decision: either isolate them in a runtime-owned frame, or define the exposure as intended interop.
4. The precise semantics of `LOAD`, including repeated loads, load-once behavior, and how DATA, labels, `SHARED` variables, and procedures from several `.bas` files combine in the shared runtime.
5. The exact source of `ENVIRON$` values (`getenv()` vs. `$_ENV`).
6. The PHP-visible naming and registration strategy for V2 PASIC functions.
7. Whether PHP calls to PASIC functions share state with an already loaded PASIC program or create an independent execution context.
8. The exact conversion and error rules for PHP-to-PASIC calls, including by-reference parameters.
9. The runtime representation and ownership rules for PASIC arrays and opaque zvals.
10. The IR's exact form (instruction set, control-flow graph, typing) and the capability model shared by backends. *Current state:* linear, typed three-address code with labels (`src/ir/ir.hpp`). All QuickBASIC type decisions are made during lowering, temporaries are single-use, and runtime operations are named abstractly (`RuntimeFn`). A basic-block view can be derived from it when optimizations need one. The capability model does not exist yet.
11. How by-reference argument passing to `SUB`/`FUNCTION` lowers to Zend (`SEND_REF` vs. runtime-managed slots).
12. The host API through which an embedder supplies input streams on web SAPIs.
13. The full error-number table, including PASIC-specific numbers.

These decisions should be documented before their respective features are finalized.
