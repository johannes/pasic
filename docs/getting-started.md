# Getting started

## Building

PASIC is built in a container with clang 21, libc++, CMake, Ninja, and PHP 8.4:

```sh
make image      # once: build the pasic-dev container
make test       # configure, build, and run all tests
make shell      # interactive shell in the container
```

On a host with the same tools, `./build.sh` builds directly. The result is the PHP extension `build/src/pasic.so` and the command-line tool `build/src/pasic`.

## Running a program

A PASIC program is a `.bas` file. PHP runs it like a PHP script once the extension is loaded:

```sh
php -d extension=build/src/pasic.so hello.bas
./pasic-run hello.bas                         # the same, inside the container
./pasic-run -d pasic.audio=out.wav game.bas   # PHP options go before the file
```

Arguments after the file name are available through `COMMAND$`.

## Running a program from PHP

PHP code can `include` or `require` a `.bas` file. The file is compiled once and cached by opcache like a PHP file:

```php
<?php
include "report.bas";          // runs the module-level code
echo pasic\total(3, 4), "\n";  // calls FUNCTION Total% from report.bas
```

See [Calling PASIC from PHP](extensions/calling-from-php.md).

Web servers work too (for example PHP-FPM with the extension loaded): `PRINT` writes to the response, and `GET$`, `POST$`, `COOKIE$`, and `SERVER$` read the request ([PHP variables](extensions/php-variables.md)). The [address book website](examples/website.md) is a complete example that runs on PHP's built-in web server.

## Compile errors and runtime errors

Errors in the source are reported before the program starts. In PHP they are a `ParseError` with the `.bas` file and line:

```
PHP Parse error:  type mismatch in /work/t.bas on line 1
```

A runtime error that is not trapped with `ON ERROR` ends the program with a `PasicError` exception. Its code is the BASIC error number:

```
PHP Fatal error:  Uncaught PasicError: Input past end of file in /work/t.bas:3
```

PHP code that calls PASIC can catch `PasicError` like any other exception.

## Settings

| ini setting | Default | Meaning |
|---|---|---|
| `pasic.console` | `auto` | Text screen and keyboard in the PHP CLI: `auto`, `ansi` (draw on the terminal), `snapshot` (print the screen as text, read keys from standard input), or `off`. See [Console programs](qbasic/console.md). |
| `pasic.lpt1` | empty | File or stream that `LPRINT` appends to. Empty means there is no printer (error 25). |
| `pasic.audio` | `auto` | Sound for `PLAY`, `SOUND`, and `BEEP`: `auto`, `device`, `off`, or a `*.wav` file to record to. |

## The `pasic` command-line tool

`build/src/pasic` shows what the compiler does with a program, and runs programs without PHP:

```sh
pasic --tokens program.bas   # token stream
pasic --ast program.bas      # syntax tree (default)
pasic --ir program.bas       # intermediate representation
pasic --run program.bas      # run with the built-in interpreter
```

`--run` is a reference interpreter for testing. It has no PHP, so the PHP features compile but raise error 73 (`Advanced feature unavailable`) when they run, and it has no console, so console statements are compile errors.
