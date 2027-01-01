# PASIC

PASIC is a BASIC dialect modelled on Microsoft QuickBASIC 4.5 and QBasic 1.1. It compiles `.bas` files to Zend opcodes and runs them inside PHP 8.4 as a native extension, so a BASIC program can call PHP functions, use PHP objects, and be called from PHP.

```basic
PRINT "Hello from "; \PHPVERSION$()        ' a PHP function call
FOR i% = 1 TO 3
    PRINT i%; "squared is"; i% * i%
NEXT
```

## How this documentation is organised

These pages assume that you know QuickBASIC or QBasic. They do not explain BASIC from the beginning. They describe what PASIC supports and **how it differs** from QuickBASIC.

- **[Getting started](getting-started.md)** shows how to build PASIC and run programs, from the command line and from PHP.
- **[How it works](how-it-works.md)** shows the fundamentals of running another language on the Zend VM: taking over `zend_compile_file` and building op arrays, with the first PASIC of 2009 as the example.
- **[QuickBASIC compatibility](qbasic/index.md)** goes through the language area by area: what works as in QuickBASIC, what works differently, and what is left out.
- **[PASIC extensions](extensions/index.md)** describes the features that QuickBASIC does not have, mostly for working with PHP.
- **[Examples](examples/website.md)** walk through complete programs, such as a small website.

## At a glance

| | QuickBASIC 4.5 | PASIC |
|---|---|---|
| Runs on | DOS | PHP 8.4 (CLI and web servers), as Zend opcodes; opcache and the JIT apply |
| `INTEGER` / `LONG` | 16 / 32 bits | Both are 64-bit native integers, or 16 / 32 bits with [`OPTION TYPES QB`](qbasic/types.md#option-types-qb) |
| `SINGLE` / `DOUBLE` | 32 / 64-bit floating point | Both are 64-bit doubles, or 32 / 64 bits with `OPTION TYPES QB` |
| Line numbers | Optional | Optional; they are labels |
| Text screen, keyboard, sound | Always | Only in the PHP command line ([console](qbasic/console.md)) |
| Graphics | On the screen | Into PHP's GD images, with the gd extension ([graphics](qbasic/graphics.md)) |
| Hardware ports, `SHELL`, `CHAIN` | Yes | No ([left out](qbasic/unsupported.md)) |
| Libraries | `$INCLUDE`, `COMMON`, linked modules | [`LOAD`](extensions/load.md) for `.bas` and `.php` files |
| Foreign calls | `CALL ABSOLUTE`, `CALL INTERRUPT`, `DECLARE … CDECL` | [PHP functions](extensions/php-functions.md), [objects](extensions/objects.md) |

QBasic's sample programs `MONEY.BAS` and `NIBBLES.BAS` run without changes.

## Source and author

PASIC is written by Johannes Schlüter. The source code, issues, and these pages are on GitHub: [github.com/johannes/pasic](https://github.com/johannes/pasic). PASIC is licensed under the [BSD 3-Clause License](https://github.com/johannes/pasic/blob/master/LICENSE), like PHP itself.
