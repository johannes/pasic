#pragma once
// The runtime function list as an X-macro (pasic.ir). Macros cannot be
// exported from a module, so it lives in this header.

// Operations implemented by the runtime library or the host, named
// abstractly; each backend maps them to its own calls. `chan` arguments are
// output/input channels: 0 the screen (host output stream), -1 the printer,
// n > 0 file number n, -2 the graphics screen (IPRINT).
#define PASIC_RUNTIME_FUNCTIONS(X)                                                         \
    /* PRINT, LPRINT, PRINT #, WRITE */                                                    \
    X(PrintString, "print_string")    /* (chan, s) */                                      \
    X(PrintInteger, "print_integer")  /* (chan, i) number with leading/trailing space */   \
    X(PrintDouble, "print_double")    /* (chan, d) */                                      \
    X(PrintZone, "print_zone")        /* (chan) ',' */                                     \
    X(PrintNewline, "print_newline")  /* (chan) */                                         \
    X(PrintTab, "print_tab")          /* (chan, col) TAB(col) */                           \
    X(PrintSpc, "print_spc")          /* (chan, n) SPC(n) */                               \
    X(UsingBegin, "using_begin")      /* (chan, format) PRINT USING */                     \
    X(UsingNumber, "using_number")    /* (chan, d) */                                      \
    X(UsingString, "using_string")    /* (chan, s) */                                      \
    X(UsingValue, "using_value")      /* (chan, opaque) converted to what the next field  \
                                         takes, as an assignment would */                  \
    X(UsingEnd, "using_end")          /* (chan) trailing literal text */                   \
    X(WriteString, "write_string")    /* (chan, s) quoted */                               \
    X(WriteNumber, "write_number")    /* (chan, d) */                                      \
    X(WriteValue, "write_value")      /* (chan, opaque) by its PHP type: strings quoted,  \
                                         numbers, booleans -1/0, null an empty field */      \
    X(WriteSeparator, "write_separator") /* (chan) ',' */                                  \
    /* INPUT, LINE INPUT */                                                                \
    X(InputBegin, "input_begin")      /* (prompt, question_mark, fields) keyboard: read a  \
                                         line with one field per character of `fields` ('n'  \
                                         number, 's' string), else "Redo from start" */      \
    X(InputNumber, "input_number")    /* (chan) -> d */                                    \
    X(InputString, "input_string")    /* (chan) -> s */                                    \
    X(LineInput, "line_input")        /* (chan) -> s */                                    \
    /* numbers */                                                                          \
    X(CInt, "cint")                   /* (d) -> i, round half to even, error 6 */          \
    X(StrCmp, "strcmp")               /* (s, s) -> i <0, 0, >0 by bytes */                 \
    X(Int, "int")                     /* (d) -> d floor */                                 \
    X(Fix, "fix")                     /* (d) -> d truncate */                              \
    X(Abs, "abs")                     /* (n) -> n same type */                             \
    X(Sgn, "sgn")                     /* (d) -> i */                                       \
    X(Sqr, "sqr")                     /* (d) -> d */                                       \
    X(Sin, "sin")                                                                          \
    X(Cos, "cos")                                                                          \
    X(Tan, "tan")                                                                          \
    X(Atn, "atn")                                                                          \
    X(Exp, "exp")                                                                          \
    X(Log, "log")                                                                          \
    X(Rnd, "rnd")                     /* (d) -> d */                                       \
    X(Randomize, "randomize")         /* (d) */                                            \
    X(Timer, "timer")                 /* () -> d */                                        \
    /* strings */                                                                          \
    X(Len, "len")                     /* (s) -> i */                                       \
    X(Chr, "chr")                     /* (i) -> s */                                       \
    X(Asc, "asc")                     /* (s) -> i */                                       \
    X(Space, "space")                 /* (i) -> s */                                       \
    X(StringChr, "string_chr")        /* (n, code) -> s  STRING$(n, 65) */                 \
    X(StringStr, "string_str")        /* (n, s) -> s     STRING$(n, "A") */                \
    X(StrInteger, "str_integer")      /* (i) -> s  STR$ */                                 \
    X(StrDouble, "str_double")        /* (d) -> s */                                       \
    X(Val, "val")                     /* (s) -> d */                                       \
    X(Left, "left")                   /* (s, n) -> s */                                    \
    X(Right, "right")                 /* (s, n) -> s */                                    \
    X(Mid, "mid")                     /* (s, start, len or -1) -> s */                     \
    X(MidAssign, "mid_assign")        /* (s, start, len or -1, replacement) -> s  MID$ stmt */ \
    X(LTrim, "ltrim")                 /* (s) -> s */                                       \
    X(RTrim, "rtrim")                 /* (s) -> s */                                       \
    X(UCase, "ucase")                 /* (s) -> s */                                       \
    X(LCase, "lcase")                 /* (s) -> s */                                       \
    X(InStr, "instr")                 /* (start, s, find) -> i */                          \
    X(Hex, "hex")                     /* (i) -> s */                                       \
    X(Oct, "oct")                     /* (i) -> s */                                       \
    X(FixStr, "fixstr")               /* (s, n) -> s padded with spaces / truncated */     \
    X(Mkd, "mkd")                     /* (d) -> s 8-byte IEEE */                           \
    X(Cvd, "cvd")                     /* (s) -> d */                                       \
    X(Mks, "mks")                     /* (d) -> s 4-byte IEEE */                           \
    X(Cvs, "cvs")                     /* (s) -> d */                                       \
    X(Mki, "mki")                     /* (i) -> s 2-byte */                                \
    X(Cvi, "cvi")                     /* (s) -> i */                                       \
    X(Mkl, "mkl")                     /* (i) -> s 4-byte */                                \
    X(Cvl, "cvl")                     /* (s) -> i */                                       \
    X(VarptrString, "varptr_string")  /* (s) -> s  VARPTR$ of a string, for DRAW/PLAY X */  \
    X(VarptrNumber, "varptr_number")  /* (d) -> s  VARPTR$ of a number, for DRAW/PLAY = */  \
    X(Mksmbf, "mksmbf")               /* (d) -> s 4-byte Microsoft Binary Format */        \
    X(Cvsmbf, "cvsmbf")               /* (s) -> d */                                       \
    X(Mkdmbf, "mkdmbf")               /* (d) -> s 8-byte Microsoft Binary Format */        \
    X(Cvdmbf, "cvdmbf")               /* (s) -> d */                                       \
    X(Date, "date")                   /* () -> s mm-dd-yyyy */                             \
    X(Time, "time")                   /* () -> s hh:mm:ss */                               \
    /* arrays and records */                                                               \
    X(Dim, "dim")                     /* (default, lower1, upper1, ...) -> array */        \
    X(Index, "index")                 /* (array, i1, ...) -> key, error 9 if out of range */ \
    X(LBound, "lbound")               /* (array, dim) -> i */                              \
    X(UBound, "ubound")               /* (array, dim) -> i */                              \
    X(RecordNew, "record_new")        /* (spec, class) -> a new record (designs/RECORDCLASSES.md) */ \
    X(RecordClass, "record_class")    /* (class, layout, line, file) declares a TYPE's class \
                                         (Zend: module start; file: Module::files index) */  \
    X(RecordAssign, "record_assign")  /* (&record, record) copies the fields */            \
    X(RecordSwap, "record_swap")      /* (&record, &record) exchanges the fields */        \
    X(RecordToPhp, "record_to_php")   /* (record) -> opaque copy */                        \
    X(RecordFromPhp, "record_from_php") /* (&record, value, class) copies the fields of a  \
                                         record object of that class, else error 13 */      \
    X(RecordCheck, "record_check")    /* (value, class) error 13 unless a record of that   \
                                         class (record parameters called from PHP) */       \
    X(ArrayPreserve, "array_preserve") /* (old, new) -> new with common elements copied */  \
    X(ArrayReset, "array_reset")      /* (array, default) -> same bounds, all default */   \
    X(ArrayCount, "array_count")      /* (array, keys) -> number of elements; keys > 0 must \
                                         equal the dimensions, else error 9  FOREACH */      \
    X(ArraySubscript, "array_subscript") /* (array, key, dim) -> subscript of element `key` \
                                         in dimension `dim` */                               \
    /* DATA */                                                                             \
    X(ReadNumber, "read_number")      /* () -> d */                                        \
    X(ReadString, "read_string")      /* () -> s */                                        \
    X(Restore, "restore")             /* (index) */                                        \
    /* files */                                                                            \
    X(Open, "open")                   /* (path, mode, number, record_length, access, lock) \
                                         access, lock: runtime FileAccess, FileLock */       \
    X(Close, "close")                 /* (number) 0: all */                                \
    X(Field, "field")                 /* (number, offset, width, &var) */                  \
    X(Get, "get")                     /* (number, record or -1) */                         \
    X(Put, "put")                     /* (number, record or -1) */                         \
    X(Lset, "lset")                   /* (&var, s) */                                      \
    X(Rset, "rset")                   /* (&var, s) */                                      \
    X(Eof, "eof")                     /* (number) -> i */                                  \
    X(Lof, "lof")                     /* (number) -> i */                                  \
    X(FreeFile, "freefile")           /* () -> i */                                        \
    X(Kill, "kill")                   /* (path) */                                         \
    X(Name, "name")                   /* (old, new) NAME old AS new */                     \
    X(MkDir, "mkdir")                 /* (path) */                                         \
    X(RmDir, "rmdir")                 /* (path) */                                         \
    X(ChDir, "chdir")                 /* (path) */                                         \
    X(Files, "files")                 /* (spec) prints the listing on the screen (chan 0) */ \
    X(Lock, "lock")                   /* (number, lock) 1 LOCK, 0 UNLOCK, whole file */    \
    X(FileWidth, "file_width")        /* (number, width) WIDTH #n */                       \
    X(FileAttr, "fileattr")           /* (number, attribute) -> i */                       \
    X(GetBytes, "get_bytes")          /* (number, record/position or -1, count) -> s */    \
    X(PutBytes, "put_bytes")          /* (number, record/position or -1, s) */             \
    X(Seek, "seek")                   /* (number, record/position)  SEEK statement */      \
    X(SeekPosition, "seek_position")  /* (number) -> i  SEEK() */                          \
    X(Loc, "loc")                     /* (number) -> i */                                  \
    X(InputChars, "input_chars")      /* (count, number) -> s  INPUT$; 0: keyboard */      \
    /* errors and program control */                                                       \
    X(OnErrorGoto, "on_error_goto")   /* (entry) 0: disable */                             \
    X(Raise, "raise")                 /* (code) ERROR n */                                 \
    /* PHP interop (DESIGN.md sections 6.2, 8, 9, 11, 16). Kind: 0 integer,  \
       1 double, 2 string, 3 opaque. */                                        \
    X(FromPhp, "from_php")            /* (value, kind) -> converted PHP call result */     \
    X(PhpConstant, "php_constant")    /* (name, kind) -> value of a PHP constant */        \
    X(Superglobal, "superglobal")     /* (source, key, kind, default or null) -> value;    \
                                         source 0 GLOBAL 1 GET 2 POST 3 COOKIE 4 SERVER     \
                                         5 ENVIRON */                                       \
    X(EnvironIndex, "environ_index")  /* (n) -> "NAME=value" of the nth variable, or "" */ \
    X(Command, "command")             /* () -> COMMAND$ */                                 \
    X(Environ, "environ")             /* (assignment) ENVIRON "NAME=value" */              \
    X(Sleep, "sleep")                 /* (seconds) SLEEP n, n > 0 */                       \
    X(Fre, "fre")                     /* (n) -> i  bytes PHP may still allocate */         \
    X(ErrorCatch, "error_catch")      /* (exception) records ERR, ERL, ERR$ (local handlers; \
                                         called by the backends) */                         \
    X(ErrorClear, "error_clear")      /* () ERR = 0 (RESUME in a local handler) */          \
    X(Trace, "trace")                 /* (on) TRON 1, TROFF 0 */                           \
    X(TraceLine, "trace_line")        /* (line) "[line]" on the screen while TRON is on;   \
                                         emitted only in programs that use TRON */           \
    X(LoadPhp, "load_php")            /* (path) LOAD "x.php": require once */              \
    X(ArrayObject, "array_object")    /* (&array, kind, length) -> PasicArray (opaque) */  \
    X(ArrayToPhp, "array_to_php")     /* (array) -> PHP array [subscript => value], nested \
                                         per dimension; records copied  TOARRAY@ */          \
    X(ArrayFromPhp, "array_from_php") /* (array, source, default, kind, length, fixed) ->  \
                                         array of the source's elements; fixed: the bounds  \
                                         of `array`, else of the integer keys  FROMARRAY */   \
    X(IterCheck, "iter_check")        /* (value) -> value; error 13 unless an array or     \
                                         Traversable  FOREACH on FE_RESET (Zend) */           \
    X(IterOpen, "iter_open")          /* (value) -> iteration (opaque); error 13 unless an  \
                                         array or Traversable  FOREACH with ON ERROR (Zend) */ \
    X(IterNext, "iter_next")          /* (iteration) -> i  -1: moved to the next element */ \
    X(IterKey, "iter_key")            /* (iteration) -> current key (opaque) */            \
    X(IterValue, "iter_value")        /* (iteration) -> current value (opaque) */          \
    X(Err, "err")                     /* () -> i */                                        \
    X(Erl, "erl")                     /* () -> i */                                        \
    X(ErrDescription, "err_description") /* () -> s  ERR$ */                               \
    X(EndProgram, "end_program")      /* () END outside module-level code */               \
    /* console capability (PHP CLI only) */                                                \
    X(Cls, "cls")                     /* (mode or -1) */                                   \
    X(Locate, "locate")               /* (row, col, cursor) -1: unchanged */               \
    X(Color, "color")                 /* (fg, bg) -1: unchanged */                         \
    X(Screen, "screen")               /* (mode, colorswitch, apage, vpage) -1: not given;  \
                                         graphics modes need the graphics capability */     \
    X(Width, "width")                 /* (cols, rows) -1: unchanged */                     \
    X(ViewPrint, "view_print")        /* (top, bottom) 0, 0: whole screen */               \
    X(Beep, "beep")                   /* () */                                             \
    X(Inkey, "inkey")                 /* () -> s */                                        \
    X(PrintSingle, "print_single")    /* (chan, d) PRINT of a SINGLE (OPTION TYPES QB) */   \
    X(StrSingle, "str_single")        /* (d) -> s  STR$ of a SINGLE */                      \
    X(WriteSingle, "write_single")    /* (chan, d) WRITE of a SINGLE */                     \
    X(NarrowInt, "narrow_int")        /* (i, bits) -> i  error 6 outside 16/32 bits */      \
    X(NarrowFloat, "narrow_float")    /* (d, single) -> d  SINGLE rounding; error 6 */      \
    X(PrinterWidth, "printer_width")  /* (width) WIDTH LPRINT; 255: unlimited */         \
    X(Lpos, "lpos")                   /* (n) -> i  printer column, 1-based */             \
    X(ScreenAt, "screen_at")          /* (row, col, attribute) -> i  SCREEN(row, col[, 1]) */ \
    X(Csrlin, "csrlin")               /* () -> i */                                        \
    X(Pos, "pos")                     /* () -> i */                                        \
    X(Peek, "peek")                   /* (address) -> i  emulated DOS memory */            \
    X(Poke, "poke")                   /* (address, byte) */                                \
    X(DefSeg, "def_seg")              /* (segment or -1) */                                \
    X(VarSeg, "varseg")               /* (variable name) -> i */                           \
    X(VarPtr, "varptr")               /* (variable name, byte offset) -> i */              \
    X(CallAbsolute, "call_absolute")  /* (offset) run emulated x86 code */                \
    X(Play, "play")                   /* (music) PLAY macro language */                    \
    X(Sound, "sound")                 /* (frequency, ticks) */                             \
    X(PlayCount, "play_count")        /* (n) -> i  PLAY(n): notes in background queue */   \
    /* graphics capability (designs/GRAPHICS.md); CLS, COLOR, SCREEN go to graphics in a    \
       graphics mode. Points: x, y (doubles), step (0/1). Colours -1: not given. */       \
    X(ScreenImage, "screen_image")    /* (image) SCREEN IMAGE: draw into a GD image */     \
    X(Image, "image")                 /* (page or -1) -> opaque GD image  IMAGE@ */        \
    X(Pset, "pset")                   /* (x, y, step, colour, preset) */                   \
    X(Line, "line")                   /* (has_start, x1, y1, step1, x2, y2, step2, colour, \
                                         box 0/1 B/2 BF, style or -1) */                    \
    X(Circle, "circle")               /* (x, y, step, radius, colour, start, end, aspect)  \
                                         angles and aspect NaN when not given */            \
    X(Paint, "paint")                 /* (x, y, step, colour, tile$ or "", border) */      \
    X(Draw, "draw")                   /* (commands) */                                     \
    X(Point, "point")                 /* (x, y) -> i  attribute, -1 outside the view */    \
    X(PointInfo, "point_info")        /* (n) -> d  POINT(n) */                             \
    X(Pmap, "pmap")                   /* (value, n) -> d */                                \
    X(View, "view")                   /* (screen, x1, y1, x2, y2, fill, border) */         \
    X(ViewReset, "view_reset")        /* () VIEW */                                        \
    X(Window, "window")               /* (screen, x1, y1, x2, y2) */                       \
    X(WindowReset, "window_reset")    /* () WINDOW */                                      \
    X(Palette, "palette")             /* (attribute, colour) */                            \
    X(PaletteReset, "palette_reset")  /* () PALETTE */                                     \
    X(PaletteUsing, "palette_using")  /* (elements$, element) colours from ArrayBytes */   \
    X(GraphicsGet, "graphics_get")    /* (x1, y1, step1, x2, y2, step2) -> s  GET image */ \
    X(GraphicsPut, "graphics_put")    /* (x, y, step, image$, verb 0-4) PUT */             \
    X(Pcopy, "pcopy")                 /* (source, destination) */                          \
    X(TextPosition, "text_position")  /* (has_position, x, y, step) IPRINT start; chan -2 \
                                         is the image text */                               \
    X(ArrayBytes, "array_bytes")      /* (array, key, element) -> s  elements from `key`   \
                                         to the end as bytes; element: 2 or 4 integer bytes,  \
                                         -4 or -8 float bytes  graphics GET/PUT arrays */    \
    X(ArrayFromBytes, "array_from_bytes") /* (array, key, element, s) -> array with the    \
                                         elements from `key` set from s; error 5 if s does   \
                                         not fit */
