# PASIC

PASIC is a QuickBASIC-style BASIC dialect that compiles to Zend opcodes and runs inside PHP 8 as a native extension. See [DESIGN.md](DESIGN.md) for the language and architecture. Consult it before major design or implementation decisions.

The user documentation is at **https://johannes.github.io/pasic/**: what PASIC supports compared with QuickBASIC, and the PASIC extensions. Its source is in [docs/](docs/index.md); build it locally with `pip install -r docs/requirements.txt && mkdocs serve`; `.readthedocs.yaml` and `.github/workflows/docs.yml` publish it on Read the Docs or GitHub Pages.

## Status

- **Front end:** a lexer and parser for the full V1 statement set (DESIGN.md §14.1), driven by the statement registry.
- **IR and lowering:** a typed intermediate representation, with the semantic checks needed for the subset below.
- **Zend backend and PHP extension (PHP 8.4):** `.bas` files run directly in PHP and work with opcache and the JIT.
- **IR interpreter:** `pasic --run` runs programs without PHP, as a reference for testing the front end and the runtime library.

The compiler handles most of QuickBASIC 4.5's general-purpose language: typed scalars and arrays, `CONST`, `SUB`/`FUNCTION` with by-reference arguments, `DEF FN`, `SHARED`, `GOSUB`, `ON GOTO`/`GOSUB`, `SELECT CASE`, `DATA`/`READ`, `ON ERROR`/`ON LOCAL ERROR`/`RESUME`, `TYPE` records, fixed-length strings, `PRINT USING`, `INPUT`, sequential, random-access, and binary files on PHP streams, DOS statements such as `MKDIR`, `NAME`, `FILES`, and `LOCK` mapped onto PHP, and the common intrinsic functions (see task_progress.md for what is left). Integers are 64 bits and `SINGLE` is a double by default; `OPTION TYPES QB` gives a file QuickBASIC's 16-bit `INTEGER`, 32-bit `LONG`, and single precision. Hardware and DOS features PASIC leaves out are compile errors that say so.

PHP interop (DESIGN.md §6.2, 8–12, 16):

```basic
LOAD "helpers.php"                  ' PHP file, run once
LOAD "lib.bas"                      ' PASIC library: SUBs, FUNCTIONs, TYPEs, CONSTs
CONST EOL$ = \PHP_EOL               ' PHP constants
n% = \STRLEN%("hello")              ' PHP functions; the suffix is the result type
d@ = \DATE_CREATE@("now")           ' @: any PHP value, kept as is
year$ = \DATE_FORMAT$(d@, "Y")
name$ = GET$("name", "anonymous")   ' GLOBAL, GET, POST, COOKIE, SERVER, ENVIRON
total# = \SUM_PRICES#(prices#())    ' arrays reach PHP functions as PasicArray objects

db@ = NEW@("PDO", "sqlite::memory:")             ' objects: NEW and METHOD
METHOD db@, "exec", "CREATE TABLE t (name TEXT)"
FOREACH row@ IN METHOD@(db@, "query", "SELECT name FROM t")  ' FOREACH: PHP arrays,
    PRINT ITEM$(row@, "name")                    ' iterators, and BASIC arrays (a())
NEXT
row@ = \JSON_DECODE@(json$, -1)                  ' PHP arrays: ITEM, APPEND, ARRAY@, MAP@
PRINT ITEM$(row@, "name"); \COUNT%(ITEM@(row@, "tags"))
APPEND row@, "tags", "new"
```

Examples (run with `./pasic-run examples/<name>.bas`):

- `examples/addressbook.bas`: an address book in an in-memory SQLite database through PDO (needs the `pdo_sqlite` extension).
- `examples/website/`: an address book website in PASIC alone, with an SQLite database file and a logo drawn with graphics statements on each request, on PHP's built-in web server (`examples/website/serve`, then http://localhost:8080/; needs `pdo_sqlite` and `gd`); [the documentation](https://johannes.github.io/pasic/examples/website/) walks through it.
- `examples/jit.bas`: integer and floating-point loops to compare PHP's JIT with the interpreter; run with `JITINFO=1` for timings and JIT status.
- `examples/call_basic.php`: PHP code calling the `SUB`s and `FUNCTION`s of a PASIC library (`examples/geometry.inc.bas`): values and variables by reference, callbacks, named arguments, and reflection.
- `examples/reflection.bas`: PASIC `SUB`s and `FUNCTION`s are PHP functions (`pasic\<name>`, such as `pasic\twice` for `Twice%`); the program finds and describes its own procedures with PHP's Reflection API.

With PHP's gd extension, the graphics capability adds QuickBASIC's `SCREEN` modes 1, 2, 7–9, 11–13 and drawing statements (`PSET`, `LINE`, `CIRCLE`, `PAINT`, `DRAW`, `VIEW`, `WINDOW`, `PALETTE`, graphics `GET`/`PUT`, …), in every SAPI. They draw into GD images: `IMAGE@` returns the screen as a `GdImage` for PHP's image functions, `SCREEN IMAGE img@` draws into an image PHP made, and `IPRINT` draws text in PASIC's own CP437 font ([designs/GRAPHICS.md](designs/GRAPHICS.md)):

```basic
SCREEN 12
CIRCLE (320, 240), 100, 14
PAINT (320, 240), 4, 14
IPRINT (296, 232), "PASIC"
\HEADER("Content-Type: image/png")
\IMAGEPNG(IMAGE@)
```

In the PHP CLI, the console capability adds `CLS`, `LOCATE`, `COLOR`, `INKEY$`, `PLAY`/`SOUND`/`BEEP` with real audio, `LPRINT`, `PEEK`/`POKE`, and a small `CALL ABSOLUTE` (DESIGN.md §14.9). Elsewhere these statements are compile errors. With it, QBasic's `MONEY.BAS` and `NIBBLES.BAS` run unchanged:

```sh
tests/nibbles/fetch.sh            # the programs are not part of the repository
./pasic-run tests/nibbles/NIBBLES.BAS
./pasic-run tests/nibbles/NIBBLES-TIMED.BAS
```

NIBBLES times its delay loop against `TIMER` at the start, which on a fast machine measures mostly noise, so the game runs several times too fast. `fetch.sh` also writes `NIBBLES-TIMED.BAS`, which sleeps with PHP's `usleep()` instead and plays at the speed the game intends.

| ini setting | Default | Meaning |
|---|---|---|
| `pasic.console` | `auto` | `auto`, `ansi` (render to the terminal), `snapshot` (print the screen as text; keys from stdin), or `off` |
| `pasic.lpt1` | empty | File or stream that `LPRINT` appends to; empty means no printer (error 25) |
| `pasic.audio` | `auto` | `auto` (audio device on a terminal), `device`, `off`, or a `*.wav` file to record to |

## Installing with PIE

Releases carry pre-built binaries for PHP 8.4 (NTS) on Linux x86_64 and arm64 with glibc (the release notes give the minimum glibc version). [PIE](https://github.com/php/pie) installs them; PASIC is not on Packagist, so add the repository first:

```sh
pie repository:add vcs https://github.com/johannes/pasic
pie install johannes/pasic
```

Without a matching binary, PIE builds from source through `php-ext/config.m4`, which checks for the toolchain below and then runs CMake.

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
build/src/pasic --run program.bas      # run with the IR interpreter (no PHP, no console)
```

The CLI reports errors as `file:line:col: error: message` and exits with code 1. In PHP, compile errors become a `ParseError`.

## Tests

- `tests/{lexer,parser,ir,zend,graphics}/`: golden tests. Each `.expected` file holds the output and exit code of a `.bas` (or `.php`) case. The `zend` suite runs the cases through PHP with the extension loaded, `graphics` with gd loaded as well; `interp` runs the same cases through the IR interpreter and compares them with the same expected files (except cases that need PHP or the console), and `interp_graphics` does the same for `graphics`. A `<case>.stdin` file is the case's standard input. Files named `*.inc.bas` are only included by other cases. After an intended output change, run `make update-golden` and review the diff.
- `examples/`: the examples, run as golden tests too (`examples/…`; only when PHP has `pdo_sqlite`).
- `tests/unit/`: C++ unit tests (statement registry extensibility).
- `tests/money/`, `tests/nibbles/`: run QBasic's `MONEY.BAS` and `NIBBLES.BAS` with scripted keystrokes in snapshot mode (NIBBLES also records its music to a WAV file). Skipped unless the `fetch.sh` next to them has downloaded the program.
- `tests/check_sbom.cmake`: vendored files match `sbom.cdx.json`.

## License

PASIC is licensed under the [BSD 3-Clause License](LICENSE), like PHP itself. Copyright © 2026 Johannes Schlüter. Vendored third-party code keeps its own license (DEPENDENCIES.md).
