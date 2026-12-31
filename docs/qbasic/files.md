# Files

## Same as QuickBASIC

- `OPEN file$ FOR INPUT | OUTPUT | APPEND | RANDOM | BINARY [ACCESS READ | WRITE | READ WRITE] [SHARED | LOCK READ | WRITE | READ WRITE] AS [#]n [LEN = reclen]`
- `CLOSE [[#]n, …]`, `RESET`, `FREEFILE`, `FILEATTR(n, 1)` (the mode: 1 `INPUT`, 2 `OUTPUT`, 4 `RANDOM`, 8 `APPEND`, 32 `BINARY`)
- `WIDTH #n, width`: longer lines in the file are continued on the next line (255: no limit, the default)
- Sequential files: `PRINT #`, `PRINT # USING`, `WRITE #`, `INPUT #`, `LINE INPUT #`, `INPUT$(n, #f)`, `EOF`
- Random-access files: `FIELD` (several `FIELD` statements may describe the same buffer), `LSET`, `RSET`, `GET #n[, record]`, `PUT #n[, record]`, and `MKI$`/`MKL$`/`MKS$`/`MKD$` with `CVI`/`CVL`/`CVS`/`CVD`
- Records: `GET`/`PUT #n, [position], variable` with a numeric, string, or `TYPE` variable
- Binary files: `GET`/`PUT` at a byte position, `SEEK #n, pos`, `SEEK(n)`, `LOC(n)`, `LOF(n)`
- `KILL file$`, `NAME old$ AS new$`
- Directories: `MKDIR`, `RMDIR`, `CHDIR`, `FILES [spec$]`
- `LOCK` and `UNLOCK`
- `MKSMBF$`/`MKDMBF$` and `CVSMBF`/`CVDMBF`, for numbers in Microsoft Binary Format in files written by older BASICs
- QuickBASIC's error numbers: 52 (bad file number), 53 (file not found), 55 (file already open), 58 (file already exists), 62 (input past end), 70 (permission denied), 75 (path/file access error), 76 (path not found), and so on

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

`NAME`, `MKDIR`, `RMDIR`, `CHDIR`, and `FILES` use PHP's `rename()`, `mkdir()`, `rmdir()`, `chdir()`, and `scandir()`, so they also work with stream wrappers that support them, and `open_basedir` applies. Their errors are QuickBASIC's: `NAME` gives 53 when the old name does not exist and 58 when the new one does; `MKDIR` and `RMDIR` give 75 (also for a directory that is not empty); `CHDIR` gives 76.

On a web server, `CHDIR` changes the directory for the rest of the request, as PHP's `chdir()` does.

### FILES

`FILES` prints a listing on the screen: the directory, then the names that match in columns, directories with a `/` after the name. The pattern takes DOS wildcards, `*` and `?`, which match letters in either case:

```basic
FILES                  ' everything in the current directory
FILES "*.BAS"          ' .bas files in the current directory
FILES "data/"          ' everything in data
FILES "data/*.DAT"
```

As in QuickBASIC, `FILES "data"` lists the entry named `data`, not its contents. Nothing that matches gives error 53. To work with the names in a program, use PHP's `\SCANDIR@(dir$)` or `\GLOB@(pattern$)` with [`FOREACH`](../extensions/foreach.md).

### Locks

`LOCK READ`, `LOCK WRITE`, and `LOCK READ WRITE` in `OPEN` and the `LOCK` statement take an exclusive lock on the whole file; `SHARED` and an `OPEN` without a `LOCK` clause take none. A record range (`LOCK #1, 5` or `LOCK #1, 2 TO 7`) is allowed and locks the whole file as well. When another process, or another `OPEN` of the same file, holds the lock, the statement fails at once with error 70 (`Permission denied`); it does not wait. `UNLOCK` and `CLOSE` release the lock.

The locks are the operating system's advisory locks (PHP's `flock()`): they keep out programs that lock too, not programs that just read or write.

### ACCESS

`ACCESS READ` opens a `RANDOM` or `BINARY` file for reading only: a missing file gives error 53 instead of being created. `ACCESS WRITE` opens it for writing only. For `INPUT`, `OUTPUT`, and `APPEND` the clause must match the mode, otherwise the `OPEN` gives error 75.

### Not supported

| Feature | Instead |
|---|---|
| `OPEN mode$, #n, file$` (the old GW-BASIC form) | `OPEN file$ FOR mode AS #n` |
| `FILEATTR(n, 2)` | Returns the operating system's file descriptor, or -1 for streams that have none; there is no DOS file handle |
| `IOCTL`, `IOCTL$`, `OPEN COM` | — |
