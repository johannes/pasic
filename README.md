# PASIC

PASIC is a QuickBASIC-style BASIC dialect that compiles to Zend opcodes and runs inside PHP 8 as a native extension. See [DESIGN.md](DESIGN.md) for the language and architecture. Consult it before major design or implementation decisions.

## Status

The PHP-independent front end exists: a lexer and a recursive-descent parser for the V1 statement set (DESIGN.md §14.1), driven by the statement registry. Semantic analysis, the IR, the runtime library, and the backends are not written yet.

## Building and testing

Development happens in a C++23/Clang container:

```sh
make image      # once: build the pasic-dev container
make test       # configure, build, and run all tests
make shell      # interactive shell in the container
```

Inside the container (or on a host with clang 17+, CMake, and Ninja), `./build.sh` does the same.

## Using the CLI

```sh
build/src/pasic --ast program.bas      # print the syntax tree (default)
build/src/pasic --tokens program.bas   # print the token stream
```

Errors are printed as `file:line:col: error: message`, and the exit code is 1.

## Tests

- `tests/lexer/*.bas`, `tests/parser/*.bas`: golden tests. Each `.expected` file holds the CLI output and exit code. After an intended output change, run `make update-golden` and review the diff.
- `tests/unit/`: C++ unit tests (statement registry extensibility).
