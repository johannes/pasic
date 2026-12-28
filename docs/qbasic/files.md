# Files

## Same as QuickBASIC

- `OPEN file$ FOR INPUT | OUTPUT | APPEND | RANDOM | BINARY AS [#]n [LEN = reclen]`
- `CLOSE [[#]n, …]`, `FREEFILE`
- Sequential files: `PRINT #`, `PRINT # USING`, `WRITE #`, `INPUT #`, `LINE INPUT #`, `INPUT$(n, #f)`, `EOF`
- Random-access files: `FIELD` (several `FIELD` statements may describe the same buffer), `LSET`, `RSET`, `GET #n[, record]`, `PUT #n[, record]`, and `MKI$`/`MKL$`/`MKS$`/`MKD$` with `CVI`/`CVL`/`CVS`/`CVD`
- Records: `GET`/`PUT #n, [position], variable` with a numeric, string, or `TYPE` variable
- Binary files: `GET`/`PUT` at a byte position, `SEEK #n, pos`, `SEEK(n)`, `LOC(n)`, `LOF(n)`
- `KILL file$`
- QuickBASIC's error numbers: 52 (bad file number), 53 (file not found), 55 (file already open), 62 (input past end), 75 (path/file access error), and so on

Binary layouts are QuickBASIC's: `INTEGER` takes 2 bytes, `LONG` and `SINGLE` 4, `DOUBLE` 8, `STRING * n` n bytes. Random-access and binary files written by QuickBASIC can therefore be read, and the other way round. An integer value that does not fit in 2 (or 4) bytes cannot be written in that format.

## Differences

### File names are PHP stream names

Files are opened through PHP's streams. A file name can be a path, relative to the current directory, or anything PHP's `fopen()` accepts:

```basic
OPEN "php://memory" FOR RANDOM AS #1 LEN = 64      ' a scratch file in memory
OPEN "compress.zlib://log.gz" FOR OUTPUT AS #2     ' written compressed
OPEN "php://stderr" FOR OUTPUT AS #3               ' standard error
```

PHP's restrictions such as `open_basedir` apply. File names are not converted to DOS 8.3 names, are case-sensitive where the operating system's are, and DOS device names (`SCRN:`, `CONS:`, `LPT1:`, `COM1:`) have no special meaning: `OPEN "SCRN:"` creates a file of that name.

### Not supported

| Feature | Instead |
|---|---|
| `OPEN mode$, #n, file$` (the old GW-BASIC form) | `OPEN file$ FOR mode AS #n` |
| `ACCESS` and `LOCK` clauses in `OPEN`, `LOCK`, `UNLOCK` | PHP's `\FLOCK` on a PHP stream |
| `NAME … AS` | `\RENAME(old$, new$)` |
| `MKDIR`, `CHDIR`, `RMDIR` | `\MKDIR`, `\CHDIR`, `\RMDIR` |
| `FILES` | `\SCANDIR@(dir$)` with [`FOREACH`](../extensions/foreach.md) |
| `RESET` | `CLOSE` without arguments |
| `WIDTH #n`, `FILEATTR`, `IOCTL`, `OPEN COM` | — |

The PHP calls are statements when the result is not needed: `\RENAME("a.txt", "b.txt")`. See [PHP functions](../extensions/php-functions.md).
