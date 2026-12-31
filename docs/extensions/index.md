# PASIC extensions

This section describes what PASIC adds to QuickBASIC. Most of it connects BASIC programs with PHP: PHP's functions, values, objects, and request data become available to BASIC, and BASIC procedures become available to PHP.

| Page | Adds |
|---|---|
| [PHP functions and constants](php-functions.md) | `\NAME%(…)` calls to any PHP function, `CONST X = \PHP_CONSTANT` |
| [PHP values (`@`)](opaque-values.md) | The `@` type suffix for PHP values of any kind: arrays, objects, `null`, resources |
| [Objects: NEW and METHOD](objects.md) | Creating PHP objects and calling their methods |
| [PHP arrays: ITEM and ARRAY@](arrays.md) | Reading, writing, and building PHP arrays; copying between BASIC and PHP arrays |
| [FOREACH](foreach.md) | A loop over BASIC arrays, PHP arrays, and PHP iterators |
| [Request and environment data](php-variables.md) | `GET$`, `POST$`, `COOKIE$`, `SERVER$`, `GLOBAL$`, `ENVIRON%`, … with defaults |
| [LOAD](load.md) | Using BASIC libraries and PHP files from a program |
| [Calling PASIC from PHP](calling-from-php.md) | `SUB`s and `FUNCTION`s as PHP functions, `PasicArray` |
| [Records in PHP](records.md) | `TYPE`s as PHP classes, records as objects, `PDO::fetchObject` |

## Smaller additions

These are described with the QuickBASIC feature they extend:

| Addition | Page |
|---|---|
| `_` in names; `_` at the end of a line continues the statement | [Source code](../qbasic/source.md#underscores) |
| A `<?php … __halt_compiler(); ?>` first line that keeps PHP without PASIC from showing the source | [Source code](../qbasic/source.md#a-php-guard-header) |
| `ERR$`, the error description; PHP exceptions trapped by `ON ERROR` | [Error handling](../qbasic/errors.md#err) |
| `REDIM PRESERVE` (from QuickBASIC 7) | [Variables and arrays](../qbasic/variables.md#arrays) |
| No size limits for strings and arrays; 64-bit integers | [Data types](../qbasic/types.md) |
| File names can be PHP stream URLs (`php://memory`, `compress.zlib://…`) | [Files](../qbasic/files.md#file-names-are-php-stream-names) |
| Audio recording to WAV, printer output to a file | [Console programs](../qbasic/console.md) |
| `IMAGE@`, the screen as a PHP `GdImage`; `SCREEN IMAGE img@`, drawing into PHP's images | [Graphics](../qbasic/graphics.md#image) |
| `IPRINT`, text drawn into the image | [Graphics](../qbasic/graphics.md#iprint) |

## Planned

- `ON ERROR RESUME NEXT` and `ON LOCAL ERROR GOTO`.
- Array parameters for procedures called from PHP.

## Where the extensions work

The PHP features need PHP. The `pasic --run` interpreter compiles programs that use them, but raises error 73 (`Advanced feature unavailable`) when one of them runs. It draws graphics into memory, so `IPRINT` works there, but `IMAGE@` and `SCREEN IMAGE` raise error 73.
