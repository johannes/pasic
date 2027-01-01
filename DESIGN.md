# PASIC — Language, Extension, and Implementation Design

This document is the single design reference for PASIC. It covers the language (the BASIC dialect), the PHP extension architecture, and the implementation decisions for the C++ code base.

> **Development note:** Consult this document before major design or implementation decisions. Where older notes or code comments disagree with it, this document wins.

## 1. Project overview

PASIC (PHP Advanced BASIC Interpreter / Compiler) is a BASIC dialect implemented as a native PHP 8 extension.

Its primary language reference is QuickBASIC 4.5 (and QBasic 1.1, its subset), adapted for integration with PHP. PASIC compiles BASIC source code into Zend opcodes so that the Zend VM executes PASIC programs. The Zend VM is the primary backend; the compiler is structured so that further backends can be added (see section 3.3).

PASIC programs run in any environment PHP runs in — CLI and web SAPIs alike. The language therefore covers QuickBASIC's general-purpose core and leaves out features that only make sense on a DOS machine (see section 14.8). The text console and graphics are capabilities that hosts provide where they make sense (sections 14.9 and 14.10).

The project has two interoperability directions:

- PASIC programs can call PHP functions.
- PHP programs can call PASIC `SUB`s and `FUNCTION`s as regular PHP functions (V2, section 18.2).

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

Backends:

| Backend | Status | Purpose |
|---|---|---|
| Zend opcodes | Primary; implemented | Production execution inside PHP |
| IR interpreter | Secondary; implemented (`pasic --run`) | Reference semantics and testing of the front end and runtime library without PHP; runs in the standalone CLI tool |

Further backends are possible (section 23, "Later"); none is planned yet.

The IR interpreter is a test and reference tool, not a production execution path. It has no PHP host, so PHP interop features (`\` calls, `@` values, superglobal helpers, `LOAD "*.php"`) are unavailable there.

*Current state:* the interpreter (`src/interp/`, module `pasic.interp`) runs with `pasic --run file.bas [arguments]`. Its host offers standard input and output, files through C stdio, `ENVIRON$`, `COMMAND$`, and graphics in memory (section 14.10). It has no console capability, so programs are compiled with `LowerOptions::console = false`, and console statements are compile errors. PHP interop compiles but raises error 73 (`Advanced feature unavailable`) when it runs. Its values mirror the Zend representation: arrays carry their bounds and store elements at key 1 + row-major offset, records map field names to values, and both are copied on write (on Zend, records are objects, designs/RECORDCLASSES.md; the IR's record operations give both the same semantics). Arguments are by reference: variables share their storage, and array elements and record fields are copied in and back out. The golden suite runs the Zend cases through it as well (`interp/…`) and compares them with the same expected output, except cases that need PHP or the console.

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

Current mapping (PHP 8.4):

- Module-level code becomes the file's op_array. Each `SUB` and `FUNCTION` becomes a user function named `pasic\<name>` in the function table: the PASIC name in lower case without its type suffix (`FUNCTION Twice%` is `pasic\twice`), so PHP code can call it as `pasic\twice($n)`. Its PHP signature: parameters named like PHP variables (`n%` is `$n`; a second parameter with the same name gets a number, `$a2`), passed by reference when the argument is a variable and by value otherwise (`ZEND_SEND_PREFER_REF`, as for `array_multisort()`), and a return type from the suffix (`int`, `float`, `string`; `void` for a `SUB`). The parameters have no PHP types, because PHP's JIT takes a typed by-reference parameter to always hold a reference; instead, the procedure converts each typed parameter on entry, as PASIC converts PHP values (error 13 if it cannot), in place, so a variable passed by reference keeps the converted value. PASIC callers pass the right types, so the check is one `TYPE_CHECK` per parameter. The names are predictable, and the same in every file: a procedure whose name is already a PHP function, from another PASIC file or compiling the same file twice, is a compile error (`ParseError` when included from PHP) that names the file and line of the first declaration. The module code is a function `pasic\.handler:<path>`. Procedures are called with `INIT_FCALL_BY_NAME`. All parameters are by reference; arguments that are expressions or parenthesized are copied into hidden variables first.
- Module-level variables are PHP globals named like the PASIC variable (`COUNT%`, `ROW@`, `ACCOUNT()`; a record or a variable without a type character, such as `ACC`, has none), bound with `BIND_GLOBAL` in every function that uses them, so they are visible to PHP code. Procedure locals are compiled variables of the function's frame.
- `STATIC` variables are hidden PHP globals named `<procedure function name>\<VARIABLE>`, which no PASIC name can collide with. Module-level code initializes them when the module starts. Static arrays and records are allocated on the first call, by prologue code behind a hidden static flag.
- Array elements use `FETCH_DIM_R`/`FETCH_DIM_W`/`ASSIGN_DIM`, record fields `FETCH_OBJ_R`/`FETCH_OBJ_W`/`ASSIGN_OBJ` with the property name as a constant and three cache slots, as PHP compiles `$a->field`. Passing one by reference uses `FETCH_DIM_W`/`FETCH_OBJ_W` (with `ZEND_FETCH_REF`, so a reference to a typed property keeps its type) + `SEND_REF`. A whole record is passed as its object (`ir::Arg::record`), since assigning a record copies the fields into the object and never replaces it.
- Runtime functions with a frameless variant (PHP 8.4) are called with `FRAMELESS_ICALL_0` to `_3` instead of `INIT_FCALL`/`SEND`/`DO_ICALL`, when every argument is passed by value; so far the record operations have one (designs/RECORDCLASSES.md, Performance).
- Records are objects of a class per `TYPE` (designs/RECORDCLASSES.md). Module code declares the classes when it starts (`record_class`), before any record exists.
- `GOSUB` pushes a return-site number onto a hidden local array; `RETURN` pops it with `array_pop()` and dispatches with `SWITCH_LONG`. `ON n GOTO` is a `SWITCH_LONG` too.
- `ON ERROR` uses `try`/`catch` (section 15.1).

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

### 4.1 PHP guard header

Without the extension, PHP treats a `.bas` file as template text and sends it out as it is, source code included, for example when a web server runs PHP without PASIC. A file can therefore start with a PHP block that stops PHP, and PASIC skips it:

```basic
<?php http_response_code(500); exit("This program requires PASIC."); __halt_compiler(); ?>
PRINT "Hello"
```

The header is recognized only at the first byte of a file; anywhere else `<?` is an error as before (a BASIC program cannot start with `<`). Its grammar, with any whitespace including line breaks between the parts and case-insensitive words, as in PHP:

```
header    := "<?" ["php" ws] {statement} "__halt_compiler" "(" ")" end
statement := ("exit" | "die") "(" string ")" ";"
           | "http_response_code" "(" integer ")" ";"
end       := ";" ["?>"] | "?>"
```

- `string` is a PHP string literal in single or double quotes; PASIC skips it, backslash escapes included, without interpreting it.
- `__halt_compiler()` is required: without it PHP would go on to parse the BASIC code.
- The header ends its line. The program starts on the next line, and line numbers in messages count the header's lines.
- Nothing else is allowed in the header, PHP comments included; anything else is a compile error at its position (`invalid PHP header: expected …`).
- The lexer skips the header, so it works in every file the front end reads: programs, `include`d files, `LOAD`ed libraries, and `pasic --run`.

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

Single-precision `!` and `AS SINGLE` are accepted as aliases for `#` and `AS DOUBLE`, so existing programs compile; values are stored as doubles (unless `OPTION TYPES QB`, section 5.3). `MKS$`/`CVS` still use the 4-byte IEEE format for file compatibility.

PASIC integer values use the native PHP integer size, not QuickBASIC's historical 16-bit integer representation. QuickBASIC's `LONG` suffix `&` is accepted as an alias for `%`, so existing QuickBASIC code keeps working. `OPTION TYPES QB` (section 5.3) restores QuickBASIC's sizes.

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

### 5.2 Integer overflow

Integer `+`, `-`, `*`, and negation raise error 6 (`Overflow`) when the result does not fit the native 64-bit integer, as QuickBASIC does for its 16- and 32-bit types. `INTEGER` and `LONG` share that native range; their QuickBASIC widths only matter in files (section 14.2). On Zend the check is a `TYPE_CHECK` on the result (PHP turns an overflowing integer operation into a float) followed by a call to raise error 6.

A floating-point literal that does not fit a double (`1E+400`) is a compile error.

Integer division `\` truncates toward zero; `MIN \ -1` raises error 6 too, and a zero divisor error 11. On Zend it compiles inline: PHP's `DIV` of two integers gives an integer only when the division is exact, so `a \ b` compiles to `(a - a MOD b) / b`. A variable divisor is first tested for zero; the zero branch runs a `DIV` that throws PHP's `DivisionByZeroError` (the message `intdiv()` gives, where `MOD`'s would be "Modulo by zero"), and the result gets the overflow check above. A constant divisor needs neither check (`-1` compiles as negation). Operands that are temporaries go through hidden CVs (`.diva`, `.divb`), since a TMP is consumed by its first use.

### 5.3 QuickBASIC sizes: OPTION TYPES QB

`OPTION TYPES QB`, anywhere in a file, gives that file QuickBASIC's sizes: `INTEGER` 16 bits, `LONG` 32, `SINGLE` a 32-bit float; `OPTION TYPES PHP` is the default. It is per file because a `LOAD`ed library and its user may differ, and the values stay native integers and doubles at run time, so files in the two modes share variables, records, and procedures freely.

Only the lowering changes. An `ir::Value` carries a `width` (16/32 for integers, 32 for a SINGLE, 0 for a 64-bit integer, a DOUBLE, or unknown) that `load` sets from the variable's `TypeInfo::bytes`, literals get from QuickBASIC's literal rules (integers INTEGER or LONG by size, `&H`/`&O` 16- or 32-bit patterns so `&HFFFF` is −1, floating-point literals SINGLE up to 7 digits without `D` or `#`), and operators derive: two known integers give the wider width, anything with no DOUBLE or unknown operand gives a SINGLE. Where the result's width is known, `narrow()` checks it: constants at compile time ("overflow"), other values with a call (`narrow_int` raises error 6 outside the width; `narrow_float` rounds through `float` and raises error 6 beyond its range). `store` does the same for the target's type unless the value is known to fit. `PRINT`, `STR$`, and `WRITE` of a SINGLE format 7 digits with `E` (`print_single`, `str_single`, `write_single`).

Values of unknown width (results of built-in functions other than `CINT`, `CLNG`, `CSNG`, and `RND`, PHP calls, `@` values) are not checked until they are stored. A `FOR` counter is stepped without a check, so `FOR i% = 1 TO 32767` does not overflow on its last step as in QuickBASIC.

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

*Current state:* constants whose value is fixed for the PHP build (persistent internal constants such as `PHP_INT_MAX`, `PHP_EOL`, `E_ALL`) are folded at compile time, as PHP folds them; the alias then takes the constant's type (`true`/`false` become -1/0). Any other constant, for example one a loaded PHP file defines, is looked up each time the alias is used, with the type of the alias's suffix or `DEFtype`; an undefined constant raises error 5. Namespaced constants (`\NS\NAME`) and class constants (`\Cls::NAME`, `\NS\Cls::NAME`, written without blanks) work the same way; `\Cls::class` is the class name as a string, folded at compile time. Enum cases are objects, so they cannot be imported. `\Cls::name()` is a compile error: PHP calls take functions only (see designs/METHOD.md for static methods). An alias cannot be opaque (`@`).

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

`DEF FN` functions (single-line `DEF FNname(params) = expr` and blocks ending in `END DEF`, left with `EXIT DEF`) are parsed into a `FUNCTION` (`ProcedureStmt::def_fn`) whose variables other than the parameters and `STATIC` ones bind to the module's globals, as in QuickBASIC.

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

*Current state (Zend):*

- `\NAME(args)` compiles to `INIT_FCALL_BY_NAME`, so functions are resolved at run time (functions from a later `LOAD "x.php"` work); an unknown function raises PHP's `Error`.
- Arguments are sent by value, so PHP cannot change the type of a typed PASIC variable. The exception is an `@` variable, which PHP may receive by reference (`SEND_VAR_EX`), for example the `$matches` of `preg_match`. A whole array `a()` is passed as a `PasicArray` sharing its storage (section 12.1). A record is passed as its object, which PHP sees and changes like the variable (designs/RECORDCLASSES.md).
- The result conversion is strict: `null` becomes 0 or `""`; `true`/`false` become -1/0; integers convert to doubles and strings; a double converts to an integer only when it is integral and in range; a numeric string converts to a number; arrays, objects, and resources convert only to `@`, except objects with `__toString` to strings. Everything else raises error 13 with a description of the value.
- A call used as a value needs a suffix. `\NAME` without parentheses outside `CONST` is a compile error.
- Exceptions propagate as usual. Under `ON ERROR` they are trapped like PASIC errors: `ERR` is 13 for a `TypeError`, 5 for an `ArgumentCountError` or `ValueError`, 11 for a `DivisionByZeroError`, 6 for another `ArithmeticError`, and 255 for any other exception; `ERR$` is the exception's message.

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

*Current state:* PHP arrays are read and changed through intrinsics rather than indexing syntax: `ITEM<suffix>(a@, key, …)` reads (a missing key is `null`), `ITEM(a@, key, …) = v` writes, `APPEND a@ [, key …], v` appends, `HASITEM%` is `isset()`, `REMOVE` is `unset()`, `ARRAY@(…)` and `MAP@(…)` build arrays, and `TOARRAY@(a())` / `FROMARRAY a(), src@` copy between BASIC and PHP arrays. They compile to PHP's array opcodes (`FETCH_DIM_IS`, `ASSIGN_DIM`, `UNSET_DIM`, `INIT_ARRAY`, …) with explicit checks for error 13; see designs/PHPARRAYS.md. Methods are called with `METHOD` (section 10); object properties remain unavailable.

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

*Current state:* `@` is a type of its own in the IR (`Type::Opaque`); on Zend the variable simply holds the zval, so PHP's reference counting, copy-on-write, and garbage collection apply unchanged. `@` variables start as `null`, can be assigned any scalar or another `@` value, passed to and returned from `SUB`/`FUNCTION`, stored in `@` arrays, and assigned to typed variables (converted by the rules of section 8.1). Arithmetic and comparisons of `@` values are compile errors (type mismatch). `PRINT` writes an `@` value as PHP's `echo` does (IR `PhpToString`, on Zend a `CAST` to string). `WRITE` writes it by its PHP type so that `INPUT #` reads it back (strings quoted, booleans -1/0, `null` an empty field; runtime `write_value`), and in `PRINT USING` the next field decides the conversion, by the assignment rules (runtime `using_value`).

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

*Current state:* objects are created and used without PHP wrappers through `NEW` and `METHOD`, which take the class or object, the method name, and the arguments in the shape of a PHP call, with a type suffix for the result (designs/METHOD.md):

```basic
db@ = NEW@("PDO", "sqlite::memory:")
METHOD db@, "exec", "CREATE TABLE t (n INTEGER)"     ' statement form: result discarded
rows% = METHOD%(db@, "exec", "INSERT INTO t VALUES (1)")
now@ = METHOD@("DateTimeImmutable", "createFromFormat", "Y-m-d", "2024-01-02")  ' static: class name as $
```

- An `@` operand is the object of an instance call (error 13 if it holds no object); a string operand names the class of a static call. Class and method names may be computed. Arguments and result conversions follow section 8.1; exceptions map to `ERR` the same way.
- Class constants come in through `CONST` (`CONST MODE% = \PDO::FETCH_ASSOC`, `\Ns\Cls::class`), and `FOREACH` walks arrays and `Traversable` objects (section 14.1, designs/FOREACH.md).
- On Zend these compile to PHP's own opcodes (`NEW`, `INIT_METHOD_CALL`, `INIT_STATIC_METHOD_CALL`, `FETCH_CLASS`), so opcache and the JIT treat them like PHP's own calls.
- There is still no property syntax and no `.`/`->` operator. `examples/addressbook.bas` shows the result with PDO and SQLite.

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

*Current state:* the helpers take `$`, `%`, `&`, `!`, `#`, and `@` suffixes (`ENVIRON` not `@`). A missing key or `null` gives the default, or 0, `""`, `null` without one; so does an empty string requested as a number. Other values convert by the rules of section 8.1, so an array requested as a string, or a non-numeric string requested as a number, raises error 13. `GLOBAL` reads the global symbol table; `GET`, `POST`, `COOKIE`, and `SERVER` read the superglobal arrays, arming PHP's just-in-time auto globals first. `ENVIRON` uses the SAPI's environment, then `getenv()` (open decision 5: `$_ENV` is not used, because `variables_order` usually leaves it empty). `ENVIRON$(n)` returns the nth `NAME=value` entry, or `""` past the end. `COMMAND$` returns the CLI arguments after the script, separated by spaces, with their case kept (unlike QuickBASIC), and `""` on other SAPIs.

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

Current state of the Zend backend: arrays are stored as plain PHP arrays with the bounds at key 0 (`[lower1, upper1, lower2, upper2, …]`) and the elements at keys `1 + row-major offset`. The runtime's `index()` maps subscripts to keys and raises error 9 for out-of-range subscripts. Records (`TYPE`) are objects: every `TYPE` is a final class `pasic\<Name>` extending the internal abstract class `PasicRecord`, with a typed property per field (designs/RECORDCLASSES.md). Each record variable and array element owns one object; assignment copies fields into it.

`PasicArray` (final, not constructible from PHP) wraps a reference to the PASIC array variable, so PHP sees and makes changes in place, and a later `REDIM` or `ERASE` in PASIC is visible through the object:

- `get(...$subscripts)`, `set($value, ...$subscripts)`; `$a[$i]` for one-dimensional arrays. Values written are converted to the element type by the rules of section 8.1, and fixed-length strings are padded. Out-of-range subscripts raise error 9 (`PasicError`). Appending and `unset()` are rejected: the bounds are fixed. The elements of a record array are its record objects; assigning one copies the fields of a record of the same class into it.
- `count()` (number of elements), `dimensions()`, `lbound($dim = 1)`, `ubound($dim = 1)`.
- `toArray()` and iteration: `[subscript => value]`, nested per dimension.
- The object keeps the array alive and takes part in cycle collection.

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

Implemented (V2):

- `REDIM`
- `REDIM PRESERVE`: keeps the elements whose subscripts exist in both the old and the new bounds, matched by subscript, not by position. The number of dimensions cannot change.
- `ERASE`: resets every element of a static array (constant bounds in `DIM`) to its default; frees a dynamic array (`REDIM`, or `DIM` with variable bounds), so every subscript raises error 9 until the next `REDIM`.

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
2. Every core statement must behave sensibly on both CLI and web SAPIs. Output and input go through the host's output and input streams (section 20.1). The screen, cursor, color, and keyboard model exists only as the console capability (section 14.9), which only the PHP CLI provides.
3. Every core statement must be implementable on top of the backend-neutral IR plus the runtime library, without hardware or DOS emulation. The console capability's small DOS emulation (section 14.9) is the exception, kept out of the core language.

### 14.1 V1 statement set

| Group | Statements |
|---|---|
| Comments | `REM`, `'` |
| Declarations | `CONST`, `DIM`, `DIM SHARED`, `SHARED`, `STATIC` (statement and `SUB … STATIC` / `FUNCTION … STATIC`), `OPTION BASE`, `DEFINT`/`DEFDBL`/`DEFSTR` (plus `DEFLNG`, `DEFSNG` as aliases), `DECLARE` |
| Assignment | `LET` (optional), `SWAP`, `MID$` statement form (`MID$(A$, 2, 3) = "xyz"`) |
| Selection | Single-line `IF … THEN … ELSE`; block `IF` / `ELSEIF` / `ELSE` / `END IF`; `SELECT CASE` with `CASE x`, `CASE a TO b`, `CASE IS < x`, `CASE ELSE`, `END SELECT` |
| Loops | `FOR … TO … STEP` / `NEXT`; `FOREACH [key, …,] value IN source` / `NEXT` (also `FOR EACH`; below); `WHILE` / `WEND`; `DO [WHILE|UNTIL]` / `LOOP [WHILE|UNTIL]`; `EXIT FOR`, `EXIT DO` |
| Jumps | `GOTO`, `GOSUB` / `RETURN`, `ON n GOTO`, `ON n GOSUB` |
| Procedures | `SUB` / `END SUB`, `FUNCTION` / `END FUNCTION`, `CALL`, `EXIT SUB`, `EXIT FUNCTION` (section 7) |
| Data | `DATA`, `READ`, `RESTORE` (section 13) |
| Output | `PRINT` (with `;`, `,`, `TAB`, `SPC`), `PRINT USING`, `WRITE` |
| Input | `INPUT`, `LINE INPUT` |
| Errors | `ON ERROR GOTO`, `RESUME`, `ERROR n` (section 15) |
| Program | `END`, `STOP`, `SYSTEM` (alias for `END`), `RANDOMIZE` |
| PASIC extensions | `LOAD` (section 16), PHP calls as statements (section 8), `METHOD` (section 10), `FOREACH`, `ITEM(…) =`, `APPEND`, `REMOVE`, `FROMARRAY` (section 9, designs/PHPARRAYS.md) |

Line labels may be alphanumeric (`Start:`) or, for compatibility, plain line numbers (`100 PRINT "x"`). A line number is a label.

`FOREACH` (designs/FOREACH.md) walks a BASIC array written `name()` or a PHP array or `Traversable` held in an `@` value, and stores each key and value in ordinary typed variables, converting them as PHP call results are converted (section 8.1):

```basic
FOREACH i%, name$ IN names$()          ' a BASIC array: the subscripts are the keys
FOREACH row%, col%, cell# IN grid#()   ' one key variable per dimension
FOREACH column$, value$ IN row@        ' a PHP array or Traversable: one key
```

The value variable comes last, the keys before it, as in PHP. BASIC arrays are visited in storage (row-major) order; both kinds of source are walked as a snapshot taken at the start. `EXIT FOR` leaves the loop. Under `ON ERROR`, `RESUME NEXT` after a failed conversion continues with the next element.

### 14.2 V2 statement set

Implemented:

- `TYPE … END TYPE` user-defined record types with `STRING * n`, numeric, and nested record fields; `DIM x AS type`, arrays of records, `AS INTEGER`/`LONG`/`DOUBLE`/`SINGLE`/`STRING [* n]` on `DIM` and parameters; record assignment copies the value; member access `a(i).field` and `a(i).inner.field`. On Zend each `TYPE` is a PHP class and each record an object of it (designs/RECORDCLASSES.md)
- Fixed-length strings (`STRING * n`): start as NUL bytes, assignments pad with spaces or truncate
- `REDIM`, `REDIM PRESERVE`, `ERASE` (section 12.3)
- The `MID$` statement: `MID$(s$, start[, length]) = replacement` overwrites in place and never changes the length of `s$`
- File I/O: `OPEN … FOR INPUT|OUTPUT|APPEND|RANDOM|BINARY AS #n [LEN = n]`, `CLOSE`, `PRINT #`, `PRINT # USING`, `WRITE #`, `INPUT #`, `LINE INPUT #`, `KILL`; random access with `FIELD`, `LSET`, `RSET`, `GET`, `PUT`; `EOF`, `LOF`, `FREEFILE`, `MKI$`/`MKL$`/`MKS$`/`MKD$` and `CVI`/`CVL`/`CVS`/`CVD`. Several `FIELD` statements on one file may describe overlapping layouts of the same record buffer, as in QuickBASIC.

  `GET`/`PUT #n, [position], variable` read and write a variable's binary image: `INTEGER` takes 2 bytes, `LONG` and `SINGLE` 4 (`MKL$`/`MKS$`), `DOUBLE` 8, `STRING * n` n bytes, a variable-length string its current length, and a record its fields in order. For `RANDOM` files the position is the record number and the image may not exceed the record length (error 59); for `BINARY` files it is the 1-based byte position, and reading past the end gives NUL bytes. Omitting the position continues at the current one. `SEEK #n, position`, `SEEK(n)`, `LOC(n)`, and `INPUT$(n, #file)` complete byte-oriented access; `LEN` of a numeric or record variable is its size in bytes. Values themselves are always native integers and doubles: the sizes only matter in files.

  File access is pluggable: the runtime library sees files only through a stream interface and an opener supplied by the host (section 20.1). The Zend host opens PHP streams, so `php://memory`, stream wrappers, and `open_basedir` apply.
- DOS statements and functions that map onto PHP (section 14.11): `NAME`, `MKDIR`, `RMDIR`, `CHDIR`, `FILES`, `RESET`, `OPEN … ACCESS … LOCK|SHARED`, `LOCK`/`UNLOCK`, `WIDTH #n`, `FILEATTR`, `MKSMBF$`/`MKDMBF$`/`CVSMBF`/`CVDMBF`, the `ENVIRON` statement, `SLEEP`, `TRON`/`TROFF`, `CLEAR`, `FRE`

- QuickBASIC 7 PDS / VB-DOS error handling: `ON ERROR RESUME NEXT` and `ON LOCAL ERROR GOTO` (section 15)
- `CONST` values are constant expressions, folded during lowering (`emit_op` folds operations on constants everywhere); `RETURN label` (IR `GosubDrop`, then a jump); `VARPTR$` for `DRAW`/`PLAY` by value

### 14.3 PRINT and WRITE

`PRINT` writes to the host output stream. QuickBASIC formatting rules apply: `;` joins items, `,` advances to the next 14-column print zone, a trailing `;` or `,` suppresses the newline, and positive numbers print with a leading space.

`TAB(n)` and `SPC(n)` use the column position that the runtime tracks for the output stream. In web output this produces plain spaces, which is correct for text and `<pre>` output.

`PRINT USING` formats according to QuickBASIC format strings (`#`, `.`, `,`, `+`, `-`, `$$`, `**`, `^^^^`, `!`, `&`, `\ \`).

`WRITE` prints comma-separated values with strings quoted — the format `INPUT` and `INPUT #` read back.

All formatting lives in the runtime library, so it is identical on every backend.

### 14.4 INPUT and LINE INPUT

`INPUT` and `LINE INPUT` read from the host input stream.

- CLI host: standard input. The prompt goes to the output stream, as in QuickBASIC. A line with the wrong number of fields or an invalid number prints `Redo from start` and asks again (the compiler passes the field kinds to the runtime).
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

`GOSUB` calls a BASIC-style subroutine within the same procedure or module level, and `RETURN` returns to the statement after the call. `RETURN label` drops the return address (IR `GosubDrop`, error 3 without one) and jumps to the label.

This requires a PASIC return-address stack or equivalent execution state. On Zend it can be lowered to a jump plus a computed return through a per-frame return stack. The PHP function call stack does not itself implement GOSUB semantics.

`FOR`/`NEXT`, `DO`/`LOOP`, and the other loops lower to native compare-and-branch code.

### 14.8 Deliberately excluded QuickBASIC features

These are tied to PC hardware, hardware events, or the DOS process model. On a web SAPI they have no sensible meaning:

| Feature | Reason / replacement |
|---|---|
| `SCREEN` 3, 4, and 10 | Hercules, Olivetti, and monochrome EGA modes; the other modes draw into images (section 14.10) |
| `KEY`, `ON KEY`, `ON TIMER`, `ON PLAY`, `ON PEN`, `ON STRIG`, `ON COM`, `ON UEVENT`, `TIMER`/`PEN`/`STRIG`/`COM`/`UEVENT` `ON\|OFF\|STOP` | Keyboard and hardware event trapping |
| `STICK`, `STRIG`, `PEN` functions | Joystick and light pen |
| `SADD`, `BLOAD`, `BSAVE`, `INP`, `OUT`, `WAIT`, `CALL INTERRUPT[X]`, `CALLS` | Memory and hardware access |
| `SHELL`, `CHAIN`, `COMMON`, `RUN` | DOS process model — use `LOAD`, or PHP functions such as `\PROC_OPEN` |
| `SETMEM`, `IOCTL`, `IOCTL$`, `ERDEV`, `ERDEV$`, `OPEN COM`, `DATE$ =`, `TIME$ =` | DOS memory, devices, and the system clock |

Their names are reserved in the sense that matters: using one is a compile error with the reason ("INP is not supported in PASIC (hardware ports)"), from the parser for statements (`TIMER ON`, `IOCTL`, `ON UEVENT`; soft keywords, so `pen = 3` stays an assignment) and from lowering for functions (`unsupported_builtin()` in `src/ir/lower.cpp`: `INP`, `STICK`, `STRIG`, `PEN`, `ERDEV`, `ERDEV$`, `IOCTL$`, `SETMEM`, `SADD`, `CALL INTERRUPT`, …), where they would otherwise be implicit arrays. A program's own `DIM`ed array of such a name still works. `DATE$ =` and `TIME$ =` are errors in assignments.

The text screen, keyboard, speaker, printer, and the most common memory tricks are available in the PHP CLI as the console capability (section 14.9). Graphics draw into PHP images as the graphics capability (section 14.10).

### 14.9 Console capability (PHP CLI only)

Classic QuickBASIC programs drive the text screen directly. PASIC supports them through a capability that is not part of the core language: it exists only where the host provides it, and the compiler rejects its statements everywhere else ("CLS needs the console capability (PHP CLI only, see pasic.console)"). The Zend host provides it in the CLI SAPI unless `pasic.console=off`, and registers the console runtime functions only there.

| Group | Statements and functions |
|---|---|
| Screen | `CLS [0\|2]`, `LOCATE [row][, col][, cursor]`, `COLOR [fg][, bg]`, `VIEW PRINT [top TO bottom]`, `WIDTH 80, 25`, `SCREEN 0`, `CSRLIN`, `POS(0)`, `SCREEN(row, col[, attr])`, `BEEP` |
| Keyboard | `INKEY$` (characters, or `CHR$(0)` + scan code for cursor keys, Home/End, PgUp/PgDn, Ins/Del, F1–F10, Shift+Tab) |
| Sound | `PLAY` (the music macro language: notes, `N`, `O`, `<`, `>`, `L`, `P`, `T`, dots, `MN`/`ML`/`MS`, `MF`/`MB`), `PLAY(n)`, `SOUND`, `BEEP` |
| Printer | `LPRINT`, `LPRINT USING`, `WIDTH LPRINT n` (lines break at n; 255 no limit), `LPOS(n)` — appends to the file or stream named by `pasic.lpt1`; without one, error 25 (`Device fault`), which programs typically trap |
| DOS memory | `DEF SEG`, `PEEK`, `POKE`, `VARSEG`, `VARPTR`, `CALL ABSOLUTE` |

The screen is an 80×25 shadow buffer of CP437 characters with attributes. `PRINT` to the screen goes through it once the program uses the console; until then output stays a plain stream. Printing into column 80 leaves the cursor pending at the end of the line instead of scrolling, as on the PC. `VIEW PRINT` sets the scrolling region.

`pasic.console` selects the rendering:

- `auto` (default): `ansi` when standard output is a terminal, otherwise `snapshot`.
- `ansi`: the buffer is rendered to the terminal with ANSI escape sequences in the alternate screen, CP437 converted to UTF-8, CGA colors mapped to ANSI colors. The keyboard is read in raw mode. The terminal is restored at the end of the request, before PHP prints a fatal error, and on SIGINT/SIGTERM. On Windows (`src/runtime/terminal_windows.cpp`) the console is switched to virtual-terminal mode in both directions, with UTF-8 code pages: output takes the same ANSI sequences, and keys arrive as the same escape sequences, so the key decoder is shared; Ctrl-C/Break/close restore the console. The Windows terminal code has only been compiled with mingw-w64, not run; the Zend host itself (`usleep`, POSIX `read`) does not build on Windows yet.
- `snapshot`: nothing is rendered; the screen text is printed whenever `INKEY$` returns a key and at the end. Keys come from standard input. To emulate typing, a key is delivered only after the program polled an empty keyboard twice, so loops that clear the keyboard buffer do not swallow keys typed ahead. At the end of input the program ends. This mode makes console programs testable (`tests/zend/console.bas`, `tests/money`).
- `off`: no console capability.

Sound is a square wave, as from the PC speaker, so music sounds as it did. The runtime library parses `PLAY` strings and implements the timing: foreground music (`MF`, the default) makes `PLAY` wait until the notes have played; background music (`MB`) returns at once and queues up to 32 notes, as QuickBASIC's music buffer did; `SOUND` waits for the previous sound and then returns while it plays. Music settings (octave, tempo, length, style) persist between `PLAY` statements. The notes go to an audio sink supplied by the host; `pasic.audio` selects it:

- `auto` (default): the audio device when the console renders to a terminal, otherwise silence.
- `device`: the audio device; a warning and silence if none can be opened.
- `off`: silence.
- a path ending in `.wav`: the music is recorded to that file (16-bit mono, 22050 Hz), written through PHP streams at the end of the request. This makes music testable.

Music takes real time only when the console renders to a terminal (`ansi`). In snapshot mode it takes no time, so runs are deterministic; `PLAY(n)` is then always 0. `BEEP` plays an 800 Hz tone for a quarter second when sound goes to a device or file, and otherwise sends the terminal bell.

The audio device is opened through miniaudio (third_party/, DEPENDENCIES.md). It loads the platform's audio system at run time: PipeWire, PulseAudio, ALSA, or JACK on Linux; CoreAudio on macOS; WASAPI or DirectSound on Windows. Without one, sound is silent and timing is unchanged.

`SCREEN`, `COLOR`, and `CLS` are shared with the graphics capability (section 14.10): in a graphics mode they act on the graphics screen, in text mode on the console. They compile with either capability.

The DOS memory emulation is deliberately small: a 1 MiB byte array (`PEEK`/`POKE` relative to `DEF SEG`; the BIOS keyboard flags at 0:0417 exist), `VARSEG`/`VARPTR` give each variable its own emulated segment, and `CALL ABSOLUTE` interprets a tiny x86 subset — `MOV` with immediates, `INT 10h` functions 02h (set cursor) and 06h/07h (scroll window) on the console, `RETF`/`RET`. Anything else raises error 5. This covers the scroll routines QBasic's sample programs (for example `MONEY.BAS`) poke into an array.

### 14.10 Graphics capability

QuickBASIC's graphics draw into images of PHP's gd extension; designs/GRAPHICS.md is the full design. The capability (`LowerOptions::graphics`) exists where the host can make images: the Zend host in every SAPI when gd is loaded (and its image layout checks out), the IR interpreter always, with in-memory surfaces. Elsewhere the statements are compile errors ("PSET needs the graphics capability (the PHP gd extension)").

| Group | Statements and functions |
|---|---|
| Modes | `SCREEN` 1, 2, 7, 8, 9, 11, 12, 13 with pages (`apage`, `vpage`), `SCREEN 0` back to text, `COLOR` and `CLS` per mode |
| Drawing | `PSET`, `PRESET`, `LINE` (styles, `B`, `BF`), `CIRCLE` (arcs, aspect), `PAINT` (colour or tile), `DRAW` |
| Coordinates | `VIEW`, `WINDOW`, `PMAP`, `POINT(x, y)`, `POINT(n)` |
| Palette | `PALETTE`, `PALETTE USING` |
| Images | graphics `GET`/`PUT` (QuickBASIC's array layout), `PCOPY` |
| PASIC extensions | `IMAGE@` (the active page as a `GdImage`), `SCREEN IMAGE img@` (draw into a PHP image of any size, palette or true colour), `IPRINT` (text drawn into the image with PASIC's own CP437 font, formatted as `PRINT`) |

Pages are GD palette images that PHP's `imagecreate()` makes; BASIC sets their pixels directly, through a mirror of the head of libgd's image struct, so PHP's image functions and BASIC's statements work on the same image, one after the other. The algorithms (lines, circles, fill, `DRAW`) are the runtime library's (`src/runtime/graphics.cpp`), so both backends draw the same pixels. `PRINT` never draws into the image: it stays with the console or the output stream.


### 14.11 DOS statements mapped onto PHP

QuickBASIC statements that reach the DOS file system or runtime, where PHP has an equivalent. They work in every SAPI:

| Statement | Mapping |
|---|---|
| `NAME a$ AS b$` | `rename()`; error 53 if `a$` does not exist, 58 if `b$` does, 75 otherwise |
| `MKDIR`, `RMDIR`, `CHDIR` | `mkdir()`, `rmdir()` (error 75), `chdir()` (error 76) |
| `FILES [spec$]` | `scandir()` plus `is_dir()`, filtered with DOS wildcards in the runtime library (`rt::files_listing`), printed on channel 0 |
| `RESET` | `CLOSE` |
| `OPEN … ACCESS READ\|WRITE` | Mode `rb` or `cb` for `RANDOM`/`BINARY` files; a clause contradicting `INPUT`/`OUTPUT`/`APPEND` is error 75 |
| `OPEN … LOCK READ\|WRITE\|READ WRITE`, `LOCK`, `UNLOCK` | `flock(LOCK_EX \| LOCK_NB)` on the whole file (`php_stream_lock`; `flock` in the interpreter); a conflict is error 70 at once. Record ranges are evaluated and ignored. `SHARED` takes no lock |
| `WIDTH #n, w` | Line width of an open file: `OpenFile` breaks lines at `w` (255: unlimited) |
| `FILEATTR(n, 1\|2)` | The mode code; the file descriptor (`php_stream_cast` to an fd), -1 without one |
| `MKSMBF$`, `MKDMBF$`, `CVSMBF`, `CVDMBF` | Microsoft Binary Format conversion in the runtime library; error 6 on overflow |
| `ENVIRON "N=v"` | `putenv()`; an empty value removes the variable |
| `SLEEP n` | `usleep()` after flushing output; on the console a key ends it (left in the buffer). `SLEEP` without a time needs the console |
| `TRON`, `TROFF` | A program that contains `TRON` gets a `TraceLine(line)` call before every statement, which prints `[line]` on channel 0 while tracing is on; other programs pay nothing |
| `CLEAR` | Module level only. `CLOSE`, then a hidden `GOSUB` to a block placed after the function's code that resets every non-hidden variable (static arrays with `ArrayReset`, dynamic ones erased, records new). Procedure `STATIC`s and the `GOSUB` stack are kept |
| `FRE(x)` | `memory_limit` minus `zend_memory_usage()`, at most 2147483647 (the interpreter: 2147483647) |

`NAME`, `FILES`, `RESET`, `CLEAR`, `LOCK`, `UNLOCK`, `MKDIR`, `CHDIR`, `RMDIR`, `ENVIRON`, `TRON`, and `TROFF` are soft keywords in the statement registry (`StatementType::soft`): they are not reserved, and a line where an assignment follows (`name = 1`, `files(2) = 3`) stays an assignment, so programs written before these statements existed keep compiling. They cannot be labels.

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
- An error inside a `SUB` or `FUNCTION` runs the module's active handler without unwinding the procedure. `RESUME` and `RESUME NEXT` continue inside the procedure, at the failing statement or the one after it. (QuickBASIC 4.5 behaves this way for procedures in the same module.) `RESUME label` is only possible for errors raised in module-level code.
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

Implementation on Zend (section 3.4):

- When a program uses `ON ERROR`, every function (module-level code, `SUB`s, `FUNCTION`s) runs its body inside a `try`/`catch (Throwable)`, and each statement first stores its number in a hidden statement marker variable.
- The handler is compiled once more as a separate function: a copy of the module-level code entered at the handler label, with module-level variables bound to the same globals. `RESUME` returns 0, `RESUME NEXT` 1, and `RESUME label` 2 + the label's index from that function.
- The `catch` block calls the runtime's `error_trap()`, which maps the exception to an error number (`PasicError` → its code, `DivisionByZeroError` → 11, other `ArithmeticError` → 6, anything else → 255), sets `ERR`/`ERL`/`ERR$`, and calls the handler function. With its result the faulting frame jumps back to the failing statement or the next one through `SWITCH_LONG` on the marker. Without an active handler, or when the error escapes the handler, the exception is rethrown.
- Leaving the handler without `RESUME` raises error 19.

`ON ERROR RESUME NEXT` at module level is handler entry -1: `error_trap()` records the error and returns 1 (next statement) without calling a handler, and `ERR` stays set.

`ON LOCAL ERROR GOTO label`, `ON LOCAL ERROR RESUME NEXT`, and `ON ERROR RESUME NEXT` inside a procedure give that procedure its own handler (`Function::local_trap`). Hidden variables hold the active entry (`.local_entry`: 0 off, -1 resume next, k the k-th handler label), whether the handler runs (`.trapping`), and the failing statement (`.resume_stmt`). The backend's catch records `ERR` (`error_catch`), stores the statement marker in `.resume_stmt`, and jumps to IR code at `local_trap` that dispatches: inside the handler → `Rethrow` (on to the caller); entry -1 → `ResumeAt` the next statement; entry k → `.trapping = -1` and a jump to the handler label; entry 0 → `GlobalTrap`, the module handler path above. `RESUME` in the procedure clears `.trapping` and `ERR` and uses `ResumeAt` (or a jump for `RESUME label`). On Zend, `Rethrow` and `GlobalTrap` jump to code after the `CATCH`, outside the try range, so a rethrown exception is not caught by the same function again; the interpreter marks the frame instead.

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

*Current state (open decision 4):*

- `LOAD` loads each file once; a repeated `LOAD` of the same file does nothing.
- `LOAD "x.php"` runs when the statement is reached, like `require_once`, in the scope of the `LOAD` statement (module level: the global scope of a top-level program). The path is resolved relative to the directory of the executing file, then along `include_path`. A missing file raises error 53, and PHP exceptions from the file propagate.
- `LOAD "x.bas"` is resolved at compile time and must be at module level, outside blocks. The file is a library: it may contain only `SUB`, `FUNCTION`, `DECLARE`, `TYPE`, `CONST`, `DEFtype`, `DIM SHARED`, and further `LOAD`s. Its declarations are spliced in at the `LOAD` statement and share one name space with the loading program: procedures, types, constants, and shared variables are visible on both sides, and duplicates are errors. `DEFtype` applies per file, as in QuickBASIC modules. Circular loads and a missing file are compile errors.
- Errors in loaded files name that file. Procedures from a loaded file report it as their PHP file name, so runtime errors and stack traces point at it.
- Loaded `.bas` files are read through PHP streams on Zend and directly by the CLI tool.
- Because a library has no executable module-level code, all of its code runs in its own procedures. A library has no DATA and no labels at module level.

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

V1 focuses on calling PHP functions from PASIC.

### 18.2 V2: PHP calls PASIC procedures

*Implemented.* Every `SUB` and `FUNCTION` of a compiled `.bas` file is a regular PHP user function, so PHP calls it like any other function:

```basic
FUNCTION CalculateTax# (amount#, rate#)
    CalculateTax# = amount# * rate# / 100
END FUNCTION
```

```php
include "tax.bas";
$tax = pasic\calculatetax(1000.0, 19.0);
```

- **Names.** `pasic\<name>`: the PASIC name in lower case, without its type suffix (`CalculateTax#` is `pasic\calculatetax`). PHP's function names are case-insensitive, like PASIC's. The names are the same in every file, so PHP code can rely on them. A procedure whose name already exists as a PHP function (from another `.bas` file, or compiling the same file twice) is a compile error that names the file and line of the first declaration; included from PHP, it is a `ParseError`.
- **Registration.** The compile hook adds the functions to PHP's function table when the file is compiled (`include`, `require`, `LOAD`, or the main script), before its module code runs, like the functions of a PHP file. opcache caches them with the file.
- **Signature.** Parameters are named like PHP variables (`amount#` is `$amount`; a second parameter with the same PHP name gets a number, `$a2`). Named arguments work (`pasic\calculatetax(rate: 19, amount: 1000)`), and so do callbacks (`array_map('pasic\calculatetax', …)`). The return type is the `FUNCTION`'s suffix (`int` for `%` and `&`, `float` for `!` and `#`, `string` for `$`, none for `@`); a `SUB` returns `void`. Reflection shows all of it, along with the `.bas` file and lines (`examples/reflection.bas`).
- **Arguments.** Parameters "prefer" a reference (`ZEND_SEND_PREFER_REF`, as for PHP's `array_multisort()`). A variable is passed by reference, so the procedure can change it as in QuickBASIC. Any other expression is passed by value, which is how PASIC passes expressions too. Calls between PASIC procedures use `SEND_REF` with hidden copies for expressions (section 3.4).
- **Conversion.** The parameters have no PHP types, because PHP's JIT assumes a typed by-reference parameter always holds a reference, and a value passed to a "prefer reference" parameter does not. Instead, each typed parameter is converted on entry by the PHP-result rules (section 8.1): a numeric string becomes a number, a double becomes an integer only when it is integral, `null` becomes 0 or `""`. A value that cannot be converted is error 13. A variable passed by reference keeps the converted value. PASIC callers already pass the right types, so this costs one `TYPE_CHECK` per parameter. `@` parameters take any value as is. A record parameter takes a record object of its class (`record_check`, error 13 otherwise); the procedure changes that object, which is the by-reference semantics PASIC callers get. Array parameters are not converted yet.
- **Errors.** A PASIC runtime error that is not trapped by `ON ERROR` reaches the PHP caller as a `PasicError` exception whose code is the error number. PHP exceptions thrown inside the procedure pass through unchanged. Stack traces and `getFile()`/`getLine()` point to the `.bas` source.
- **State.** A procedure called from PHP runs in the same request as everything else: it sees the module-level `SHARED` variables (PHP globals, bound by name) and the runtime's state, such as open files and the screen. Whether PHP calls should instead get an execution context of their own, and how `DATA` and `ON ERROR` of the declaring file apply, is open (section 24, item 7).

`examples/call_basic.php` calls the procedures of `examples/geometry.inc.bas` from PHP; `tests/zend/names.php` covers names, conversion, errors, and clashes.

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
| Record (`TYPE Name`) | Object of the final class `pasic\Name`, extending `PasicRecord` |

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
| Files (`OPEN`, `KILL`) | PHP streams | PHP streams | In-memory streams |
| Console capability (section 14.9) | Terminal (ANSI) or snapshot | Not available | Snapshot |

Output goes through PHP's output layer, not directly to file descriptors, so output buffering, `ob_*`, and SAPI handling work as for PHP code.

File access is pluggable. The runtime library implements the file semantics (modes, file numbers, record buffers, `FIELD` layouts, `INPUT #` parsing, `EOF`) against an abstract `Stream` (read, write, seek, tell, size), and the host supplies a `StreamOpener` that maps a path and mode to a stream and reports failures as BASIC errors (53 file not found, 75 path/file access error). The Zend host's opener uses `php_stream_open_wrapper()`, so every PHP stream wrapper works and PHP's file access restrictions apply; another host plugs in its own opener.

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

The code is organized in C++20 named modules, and the standard library is used through `import std;`:

- One module per directory (`pasic.common`, `pasic.lexer`, `pasic.ast`, `pasic.parser`, `pasic.ir`, `pasic.runtime`, `pasic.audio`, `pasic.interp`); a directory with several interface files has a primary interface `module.cppm` that re-exports its partitions (`pasic.ir:lower`, `pasic.runtime:console`, ...). Implementation files are module implementation units (`module pasic.ir;`).
- Interfaces `export import` the modules their declarations use, so importing `pasic.ir` also makes `pasic.ast` and `pasic.common` available.
- Macros cannot be exported from modules. The few that exist live in plain headers: `common/macros.hpp` (`PASIC_TRY`, `PASIC_CHECK`) and `ir/runtime_functions.hpp` (the runtime function X-macro). C macros such as `errno` and `INT32_MAX` likewise need their C header (`<errno.h>`, `<stdint.h>`) next to `import std;`.
- Code that includes C headers (POSIX, PHP, miniaudio) does so in the global module fragment or, outside modules, before its `import` declarations. PHP's macros therefore never reach PASIC's modules.
- The standard library is libc++, whose `std` module is built from the sources it installs (found through `libc++.modules.json`). The PHP extension links libc++ statically with its symbols hidden: PHP and other extensions keep using the system's libstdc++, and hosts need no libc++ package. `pasic.so` exports only `get_module`.

This requires clang (tested with 21) with libc++ and its module sources, CMake 3.28 or newer, and Ninja.

### 21.2 Code organization

Everything lives under the `pasic` namespace. The PHP-independent front end (lexer, parser, AST, expressions, semantic analysis, IR) and the runtime library are kept apart from the backends and the extension code. Current layout:

| Directory | Namespace | Contents |
|---|---|---|
| `src/common/` | `pasic` (module `pasic.common`) | Source locations, diagnostics, `Result`; `PASIC_TRY` in `macros.hpp` |
| `src/lexer/` | `pasic::lexer` (`pasic.lexer`) | Tokens and lexer |
| `src/ast/` | `pasic::ast` (`pasic.ast`) | AST nodes and the AST printer |
| `src/parser/` | `pasic::parser` (`pasic.parser`) | Parser core, statement registry, core statements |
| `src/ir/` | `pasic::ir` (`pasic.ir`) | IR, AST-to-IR lowering and semantic checks, front-end pipeline |
| `src/runtime/` | `pasic::runtime` (`pasic.runtime`; `pasic.audio` for the audio device) | Runtime library: formatting, files, console, terminal, sound, host interfaces |
| `src/interp/` | `pasic::interp` (`pasic.interp`) | IR interpreter and its test host (`pasic --run`); linked into the CLI tool only |
| `src/zend/` | `pasic::zend_backend`, `pasic::zend_host` (no module: includes PHP's C headers, imports the others) | PHP extension: compile hook, Zend backend (IR to op_array), PHP host for the runtime library, PHP interop and `PasicArray` (`interop.cpp`) |
| `tests/` | — | Golden tests (`lexer/`, `parser/`, `ir/`, `zend/`, and `interp/` running the Zend cases on the interpreter), unit tests (`unit/`), MONEY and NIBBLES end-to-end tests |

The front end, IR, and runtime library build as the static library `pasic_frontend`. When `php-config` is found, the PHP extension builds as `build/src/pasic.so`. Zend-specific code goes in its own namespace and directory, so that the front end can be built without PHP headers.

### 21.3 Build and development

- All development and builds run in a C++23/Clang container (see `Dockerfile`), with build and test commands invoked from the host through a single volume mount (`build.sh`).
- CMake with Ninja is the build toolchain, for reproducible builds. Ninja is the only supported generator (`build.sh` refuses a build directory configured otherwise).
- `./pasic-run [php options] program.bas` runs one program in the container with the current directory mounted, a terminal when there is one, and the host's PipeWire/PulseAudio socket for sound.
- Third-party code is vendored unmodified under `third_party/` and recorded in `sbom.cdx.json` (CycloneDX) and `DEPENDENCIES.md`; the `deps/sbom` test checks the vendored files against the SBOM's hashes.
- `make image` builds the container; `make build` (or `make test`) builds and runs all tests in it, as the calling user.
- A standalone CLI tool (`src/main.cpp`): `pasic --tokens file.bas` dumps tokens, `pasic --ast file.bas` the AST, `pasic --ir file.bas` the IR, and `pasic --run file.bas` runs the program on the IR interpreter against the test host. This tests the front end and runtime library without PHP.
- Golden tests: each `tests/<suite>/<name>.bas` has a `<name>.expected` file holding the tool's output and exit code. After an intended change, run `make update-golden` and review the diff before committing.
- CI (GitHub Actions): `build` builds and tests every push to `master` and every pull request in the dev container; `docs` publishes the user documentation (`docs/`, MkDocs) to GitHub Pages.
- Releases: pushing a version tag (`0.2.0`, no `v`) runs `release`, which creates the GitHub release and attaches Linux binaries (x86_64, arm64) in the form PIE downloads (`composer.json`, `php-ext/`). The version is `PHP_PASIC_VERSION` in `src/zend/php_pasic.cpp`; `tests/zend/include_from_php.expected` and `sbom.cdx.json` carry it too.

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

Released: 0.1.0 (V1 and most of V2), 0.2.0 (PHP guard header, section 4.1), 0.3.0 (graphics, section 14.10), 0.4.0 (DOS statements, `DEF FN`, local error handlers, `OPTION TYPES QB`). Items without a mark are done; **open** marks the remaining work.

### V1 — Core language and PHP interoperability (complete)

- PHP 8 native extension
- Backend-independent source reader, lexer, parser, AST, semantic analysis, and IR
- Runtime library behind a host interface (CLI and web hosts)
- Zend opcode backend (primary)
- IR interpreter backend with test host, for front-end and runtime testing (`pasic --run`)
- Unnumbered source with alphanumeric labels; line numbers accepted as labels
- Type suffixes `$`, `%`, `&`, `#`, `!` (alias of `#`), and `@`; `DEFINT`/`DEFLNG`/`DEFSNG`/`DEFDBL`/`DEFSTR`
- No Boolean type; true is `-1`; bitwise logical operators
- Variables, constants, `DIM SHARED`, `SHARED`, `STATIC`
- `FUNCTION` and `SUB` with by-reference argument passing, `CALL`, `DECLARE`
- PHP function calls and PHP constant imports, class constants included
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

- PHP calls PASIC functions as regular PHP function calls (section 18.2), with compile-time registration as `pasic\<name>`
- Argument and return conversion between PHP and PASIC for scalars, `@` values, and records
- **Open:** array parameters for procedures called from PHP (section 18.2)
- **Open:** whether PHP calls to PASIC procedures share the program's state or get their own context (section 24, item 7)
- PHP exception integration: PHP exceptions are error 255 and trappable with `ON ERROR` (section 15.1)
- `TYPE … END TYPE` and `AS type` declarations; each `TYPE` is a PHP class (designs/RECORDCLASSES.md)
- `REDIM`, `REDIM PRESERVE`, `ERASE`
- File I/O on PHP streams: sequential, `RANDOM` with `FIELD`, and `BINARY` files
- DOS statements mapped onto PHP (section 14.11): directories, `NAME`, `FILES`, locks, `ACCESS`, `WIDTH #`, `FILEATTR`, MBF numbers, `ENVIRON`, `SLEEP`, `TRON`/`TROFF`, `CLEAR`, `FRE`
- `ON ERROR RESUME NEXT`, `ON LOCAL ERROR GOTO` (section 15), `DEF FN`, `RETURN label`, `CONST` expressions, `VARPTR$` for `DRAW`/`PLAY`
- `OPTION TYPES QB`: QuickBASIC's 16-bit `INTEGER`, 32-bit `LONG`, and `SINGLE` precision (section 5.3); QuickBASIC's full error-number table (docs/qbasic/errors.md)
- Compile errors naming the reason for QuickBASIC built-ins that PASIC leaves out (section 14.8)
- Further PHP integration:
  - `NEW`, `METHOD`, and `FOREACH` (designs/METHOD.md, designs/FOREACH.md), `FOREACH` on native `FE_*` opcodes
  - PHP array access: `ITEM`, `HASITEM%`, `APPEND`, `REMOVE`, `ARRAY@`, `MAP@`, `TOARRAY@`, `FROMARRAY` (designs/PHPARRAYS.md)
  - `@` values in `PRINT`, `WRITE`, and `PRINT USING`
  - The PHP guard header (section 4.1)

### Console programs (PHP CLI)

Classic programs that drive the text screen run through the console capability (section 14.9), which exists only where the host provides it:

- Text screen, keyboard, `PLAY`/`SOUND`/`BEEP` with audio output (miniaudio), `LPRINT` to a file with `WIDTH LPRINT` and `LPOS`, `SCREEN(row, col)`, DOS memory and a `CALL ABSOLUTE` subset
- QBasic's `MONEY.BAS` and `NIBBLES.BAS` run unchanged
- **Open:** the Zend host on Windows: `src/zend/php_pasic.cpp` uses POSIX calls (`read`, `usleep`); the Windows terminal code is compiled with mingw-w64 but has not run

### Graphics

QuickBASIC's graphics into PHP's GD images, in every SAPI (section 14.10, designs/GRAPHICS.md):

- `SCREEN` 1, 2, 7–9, 11–13 with pages; all drawing statements, `POINT`, `PMAP`, `VIEW`, `WINDOW`, `PALETTE`, graphics `GET`/`PUT`, `PCOPY`
- `IMAGE@`, `SCREEN IMAGE`, `IPRINT` with PASIC's own CP437 font in 8×8, 8×14, and 8×16
- The address book website draws its logo with them
- **Open:** showing the graphics screen in a terminal (kitty, sixel, or half blocks) with the console's text over it, and PNG snapshots (`pasic.graphics`)
- **Open:** checking the pixels against QuickBASIC 4.5's own (`CIRCLE` aspects and arcs, `PAINT`, `DRAW`)

### Distribution

- CI builds and tests every push; the user documentation is published on GitHub Pages
- Releases from version tags, with Linux binaries (x86_64, arm64) for PIE (section 21.3)
- **Open:** PHP versions other than 8.4 (section 24, item 1)
- **Open:** ZTS (thread-safe) PHP builds: `composer.json` declares `support-zts: false`, and they are not tested
- **Open:** release binaries for macOS and Windows (PIE's `os-families` lists Linux only)

### Open design decisions

Section 24 items 7 (state of PHP calls to PASIC procedures) and 12 (input streams on web SAPIs).

### Later / optional

- Additional backends (section 3.3)
- Property syntax for PHP objects (section 10 has methods, but no `.`/`->` on objects)

## 24. Design constraints and open decisions

The following areas require explicit specification before implementation:

1. Exact PHP 8 minor-version support and Zend compilation compatibility. *Current state:* PHP 8.4 only (enforced at build time). Version-specific opcode details are confined to `src/zend/zend_backend.cpp`, which becomes the compatibility layer when more versions are supported.
2. The compiler integration strategy for loading `.bas` files. *Current state:* the extension wraps `zend_compile_file` and compiles files ending in `.bas`, passing everything else to the previous handler. So `php prog.bas`, `include`, `require`, and `*_once` work. The hook is chained, not replaced: opcache wraps it, caches PASIC op_arrays like PHP ones, and the JIT compiles them. Compile errors are thrown as `ParseError` carrying the `.bas` file and line.
3. The lifetime and scope of PASIC variables and program state across requests (none persists, by default) and across loaded files. *Decided:* module-level variables compile to compiled variables (CVs) of the file's op_array. They are therefore visible as PHP variables of the including scope (for example `${'COUNT%'}`), and a top-level `.bas` file's variables are PHP globals. This exposure is intended interop: PHP code included with `LOAD "x.php"` and `GLOBAL$()` see the same variables. Hidden compiler variables have names that are not valid PHP identifiers (`.stmt`, `.ovf`, `.diva`, `.item`), so they cannot collide.
4. The precise semantics of `LOAD`, including repeated loads, load-once behavior, and how DATA, labels, `SHARED` variables, and procedures from several `.bas` files combine in the shared runtime. *Decided:* section 16.
5. The exact source of `ENVIRON$` values (`getenv()` vs. `$_ENV`). *Decided:* the SAPI environment, then `getenv()` (section 11).
6. The PHP-visible naming and registration strategy for V2 PASIC functions. *Decided:* section 18.2: `pasic\<name>` without the suffix, registered by the compile hook, a clash is a compile error.
7. Whether PHP calls to PASIC functions share state with an already loaded PASIC program or create an independent execution context.
8. The exact conversion and error rules for PHP-to-PASIC calls, including by-reference parameters. *Decided:* section 18.2: "prefer reference" parameters, conversion on entry by the PHP-result rules (error 13), errors as `PasicError`. Record parameters take record objects of their class (designs/RECORDCLASSES.md). *Open:* array parameters.
9. The runtime representation and ownership rules for PASIC arrays and opaque zvals. *Decided:* sections 9 (current state) and 12.1.
10. The IR's exact form (instruction set, control-flow graph, typing) and the capability model shared by backends. *Current state:* linear, typed three-address code with labels (`src/ir/ir.cppm`). All QuickBASIC type decisions are made during lowering, temporaries are single-use, and runtime operations are named abstractly (`RuntimeFn`); PHP calls are an operation of their own (`CallPhp`). A basic-block view can be derived from it when optimizations need one. The capability model is the backend's `LowerOptions`: `console` (rejected at compile time when absent) and a PHP constant resolver; PHP interop is always compiled, and a host without PHP raises error 73 at run time.
11. How by-reference argument passing to `SUB`/`FUNCTION` lowers to Zend (`SEND_REF` vs. runtime-managed slots). *Decided:* `SEND_REF` of the variable, or of a hidden copy for expressions (section 3.4); the parameters are declared `ZEND_SEND_PREFER_REF` for PHP callers (section 18.2).
12. The host API through which an embedder supplies input streams on web SAPIs.
13. The full error-number table, including PASIC-specific numbers. *Decided:* QuickBASIC's numbers and messages (`rt::error_message`), all of them, so that `ERROR n` in QuickBASIC programs gives the same messages; PASIC adds only 255 (`PHP exception`, section 15.1). The table is in docs/qbasic/errors.md.

These decisions should be documented before their respective features are finalized.
