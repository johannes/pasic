# PASIC

PASIC is a QuickBASIC-style BASIC dialect that compiles to Zend opcodes and runs inside PHP 8 as a native extension. See [DESIGN.md](DESIGN.md) for the language and architecture. Consult it before major design or implementation decisions.

## Status

- **Front end:** a lexer and parser for the full V1 statement set (DESIGN.md §14.1), driven by the statement registry.
- **IR and lowering:** a typed intermediate representation, with the semantic checks needed for the subset below.
- **Zend backend and PHP extension (PHP 8.4):** `.bas` files run directly in PHP and work with opcache and the JIT.

The compiler currently supports scalar variables (`$`, `%`, `&`, `#`, and no suffix), `CONST`, all operators, `PRINT` (`;` and `,`), `IF`/`ELSEIF`/`ELSE`, single-line `IF`, `FOR`/`NEXT`, `WHILE`/`WEND`, `DO`/`LOOP`, `EXIT FOR`/`EXIT DO`, `GOTO` with labels or line numbers, and `END`. Any other statement is rejected with a "not supported by the compiler yet" error.

## Building and testing

Development happens in a C++23/Clang container with PHP 8.4:

```sh
make image      # once: build the pasic-dev container
make test       # configure, build, and run all tests
make shell      # interactive shell in the container
```

Inside the container (or on a host with clang 17+, CMake, Ninja, and php8.4-dev), `./build.sh` does the same.

## Running PASIC programs

```sh
php -d extension=build/src/pasic.so program.bas          # run a program
php -d extension=build/src/pasic.so app.php              # app.php may include "x.bas"
```

The `pasic` CLI inspects the compiler stages:

```sh
build/src/pasic --tokens program.bas   # token stream
build/src/pasic --ast program.bas      # syntax tree (default)
build/src/pasic --ir program.bas       # intermediate representation
```

The CLI reports errors as `file:line:col: error: message` and exits with code 1. In PHP, compile errors become a `ParseError`.

## Tests

- `tests/{lexer,parser,ir,zend}/`: golden tests. Each `.expected` file holds the output and exit code of a `.bas` (or `.php`) case. The `zend` suite runs the cases through PHP with the extension loaded. Files named `*.inc.bas` are only included by other cases. After an intended output change, run `make update-golden` and review the diff.
- `tests/unit/`: C++ unit tests (statement registry extensibility).
