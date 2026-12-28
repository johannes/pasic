# Data types

## Same as QuickBASIC

- A name's type comes from its suffix, from `AS` in `DIM`, or from `DEFtype`. A name without any of these is a floating-point number.
- `$` is a string, `%` and `&` are integers, `!` and `#` are floating-point numbers.
- There is no Boolean type. Comparisons give `-1` for true and `0` for false, and any value other than 0 counts as true.
- `NOT`, `AND`, `OR`, `XOR`, `EQV`, and `IMP` work on the bits of integers, so `NOT (a = b)` is correct.
- Operator precedence is QuickBASIC's: `^`, unary `-`, `*` `/`, `\`, `MOD`, `+` `-`, comparisons, `NOT`, `AND`, `OR`, `XOR`, `EQV`, `IMP`.
- `+` joins strings. Strings and numbers do not mix: `"a" + 1` is a compile error (type mismatch).
- Numbers convert between integer and floating point automatically. Conversion to an integer rounds half to even, as in QuickBASIC (`CINT(2.5)` is 2).
- Literals: `123`, `1.5`, `1.5E3`, `2D-4`, `&H1F`, `&O17`, and literals with a suffix (`5&`, `1.5#`).

## Differences

### Integers

| | QuickBASIC | PASIC |
|---|---|---|
| `INTEGER` (`%`) | 16 bits, −32768 to 32767 | 64 bits (PHP's integer) |
| `LONG` (`&`) | 32 bits | The same type as `INTEGER` |

`&` and `AS LONG` are accepted, so existing programs compile, but they mean the same as `%` and `AS INTEGER`. `DEFLNG` is the same as `DEFINT`.

Integer `+`, `-`, `*`, and negation raise error 6 (`Overflow`) only when the result does not fit in 64 bits. A program that expects `32767 + 1` to overflow, or that relies on 16-bit wrap-around, behaves differently.

The QuickBASIC sizes still apply in files: `MKI$`, `CVI`, and `GET`/`PUT` of an `INTEGER` use 2 bytes, `MKL$`, `CVL`, and `LONG` use 4 (see [Files](files.md)). `LEN` of an `INTEGER` variable is 2 and of a `LONG` variable 4.

### Floating-point numbers

| | QuickBASIC | PASIC |
|---|---|---|
| `SINGLE` (`!`) | 32-bit IEEE | 64-bit double |
| `DOUBLE` (`#`) | 64-bit IEEE | 64-bit double |
| Default type of unsuffixed names | `SINGLE` | Double |

`!`, `AS SINGLE`, and `DEFSNG` are accepted as aliases for `#`, `AS DOUBLE`, and `DEFDBL`. Calculations are therefore more precise than in QuickBASIC, and printed numbers have more digits:

```basic
PRINT 1 / 3        ' QuickBASIC:  .3333333    PASIC:  .3333333333333333
PRINT 1E20         ' QuickBASIC:  1E+20       PASIC:  1D+20
```

`PRINT` and `STR$` show up to 16 significant digits, and the exponent letter is always `D` (the letter QuickBASIC uses for doubles). Programs that compare printed output, or that rely on single-precision rounding, may show differences.

`MKS$`, `CVS`, and `GET`/`PUT` of a `SINGLE` variable still use the 4-byte format, so files written by QuickBASIC can be read.

Floating-point overflow is not an error: a result too large for a double becomes infinity and prints as `Inf`. Division by zero is error 11, as in QuickBASIC.

### Hexadecimal and octal literals

Literals denote bit patterns in 64 bits, so `&HFFFF` is 65535, not −1 as in QuickBASIC, and `&H8000` is 32768. Write `-1` or `&HFFFFFFFFFFFFFFFF` for all bits set. `VAL("&HFFFF")` follows QuickBASIC and gives −1.

`HEX$` and `OCT$` of a negative number in the 16-bit range give 16-bit results, as in QuickBASIC (`HEX$(-1)` is `FFFF`). Smaller negative numbers give 64-bit results.

### Strings

- Strings are byte strings, as in PHP. `LEN`, `MID$`, `ASC`, and `CHR$` work on bytes. For UTF-8 text, use PHP's functions such as `\MB_STRLEN%` and `\MB_SUBSTR$`.
- There is no 32767-byte limit: a string can be as long as PHP's memory allows.
- Fixed-length strings (`STRING * n`) are supported. See [Variables and arrays](variables.md#fixed-length-strings).

### Opaque values (`@`)

PASIC adds a sixth suffix, `@`, for a PHP value of any kind. See [PHP values](../extensions/opaque-values.md).
