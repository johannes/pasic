# PASIC

PASIC is a QuickBASIC-style BASIC dialect that compiles to Zend opcodes and runs inside PHP 8 as a native extension. See [DESIGN.md](DESIGN.md) for the language and architecture. Consult it before major design or implementation decisions.

## Status

- **Front end:** a lexer and parser for the full V1 statement set (DESIGN.md §14.1), driven by the statement registry.
- **IR and lowering:** a typed intermediate representation, with the semantic checks needed for the subset below.
- **Zend backend and PHP extension (PHP 8.4):** `.bas` files run directly in PHP and work with opcache and the JIT.

The compiler handles most of QuickBASIC 4.5's general-purpose language: typed scalars and arrays, `CONST`, `SUB`/`FUNCTION` with by-reference arguments, `SHARED`, `GOSUB`, `ON GOTO`/`GOSUB`, `SELECT CASE`, `DATA`/`READ`, `ON ERROR`/`RESUME`, `TYPE` records, fixed-length strings, `PRINT USING`, `INPUT`, sequential and random-access files on PHP streams, and the common intrinsic functions. Not done yet: PHP interop (`\` calls, `@` values, `LOAD`) and a few statements (see task_progress.md).

In the PHP CLI, the console capability adds `CLS`, `LOCATE`, `COLOR`, `INKEY$`, `PLAY`/`SOUND`/`BEEP` with real audio, `LPRINT`, `PEEK`/`POKE`, and a small `CALL ABSOLUTE` (DESIGN.md §14.9). Elsewhere these statements are compile errors. With it, QBasic's `MONEY.BAS` and `NIBBLES.BAS` run unchanged:

```sh
tests/nibbles/fetch.sh            # the programs are not part of the repository
./pasic-run tests/nibbles/NIBBLES.BAS
```

| ini setting | Default | Meaning |
|---|---|---|
| `pasic.console` | `auto` | `auto`, `ansi` (render to the terminal), `snapshot` (print the screen as text; keys from stdin), or `off` |
| `pasic.lpt1` | empty | File or stream that `LPRINT` appends to; empty means no printer (error 25) |
| `pasic.audio` | `auto` | `auto` (audio device on a terminal), `device`, `off`, or a `*.wav` file to record to |

## Building and testing

Development happens in a C++23/Clang container with PHP 8.4:

```sh
make image      # once: build the pasic-dev container
make test       # configure, build, and run all tests
make shell      # interactive shell in the container
```

Inside the container (or on a host with clang 21 and libc++ with its module sources, CMake 3.28+, Ninja, and php8.4-dev), `./build.sh` does the same. The code uses C++20 modules and `import std;` (DESIGN.md §21.1).

Third-party code and other dependencies are listed in [DEPENDENCIES.md](DEPENDENCIES.md), with a CycloneDX SBOM in `sbom.cdx.json`.

## Running PASIC programs

```sh
./pasic-run program.bas                                  # in the container; current directory mounted
./pasic-run -d pasic.audio=out.wav program.bas           # PHP options go first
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
- `tests/money/`, `tests/nibbles/`: run QBasic's `MONEY.BAS` and `NIBBLES.BAS` with scripted keystrokes in snapshot mode (NIBBLES also records its music to a WAV file). Skipped unless the `fetch.sh` next to them has downloaded the program.
- `tests/check_sbom.cmake`: vendored files match `sbom.cdx.json`.
