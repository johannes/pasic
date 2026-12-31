# The original NIBBLES.BAS on PHP / ZendVM!

!!! tip "Press release, for immediate distribution"
    **The year is 2026. Your snake has been waiting since 1990.** Microsoft's QBasic 1.1 sample game `NIBBLES.BAS`, the one that shipped with MS-DOS, now runs **unchanged** on the same virtual machine that powers WordPress. Not a port. Not a remake. Not "inspired by". The 721 lines of BASIC that Sammy the Snake has always lived in, compiled to Zend opcodes, cached by opcache, and eligible for the JIT.

    Enterprise-ready. Cloud-native. Web-scale.[^webscale]

[^webscale]: Not web-scale. The text screen and the keyboard only exist in the PHP command line ([console programs](../qbasic/console.md)); on a web server, `CLS` is a compile error. Sammy does not do HTTP.

![The NIBBLES title screen, running in a Linux terminal](nibbles-title.png)

*Copyright (C) Microsoft Corporation 1990, rendered by PHP 8.4 in a Linux terminal. The red asterisks march around the border, as they always did.*

![A game of NIBBLES in progress: a yellow snake, red walls, a blue field, and the number 9 to eat](nibbles-game.png)

*Sammy has four lives left and 14,400 points, and is about to eat the 9. Every one of those blocks was put there by `PRINT CHR$(223);` going through `pasic\runtime\print_string`.*

## Playing it

`NIBBLES.BAS` is Microsoft's code, so it is not part of the repository. A script downloads it (in the dev container, after `make image` and `make build`):

```sh
tests/nibbles/fetch.sh                        # downloads NIBBLES.BAS, writes NIBBLES-TIMED.BAS
./pasic-run tests/nibbles/NIBBLES-TIMED.BAS   # the speed the game intends
./pasic-run tests/nibbles/NIBBLES.BAS         # the original, byte for byte
```

Arrow keys steer Sammy, `P` pauses, and with two players Jake uses `W`, `A`, `S`, `D`. Sound comes out of the host's speakers through PipeWire or PulseAudio, as a square wave, the way the PC speaker intended.

!!! warning "Why there is a -TIMED version"
    NIBBLES calibrates its speed at startup by timing an empty loop of 1000 iterations against `TIMER`, which ticks 18.2 times a second. On a 1990 PC that took a few ticks. On a 2026 machine running Zend opcodes it takes a few microseconds, the measurement is mostly noise, and Sammy moves several times faster than any human can steer. `NIBBLES-TIMED.BAS` sleeps instead, with a call to PHP's `usleep()` (`\USLEEP(curSpeed * 110&)`) as long as the loop would take on a PC of the time, so it plays at the intended speed and leaves the CPU idle. The unpatched `NIBBLES.BAS` is there for the purist, and for the speedrunner.

## What the snake is made of

PASIC does not interpret BASIC. It compiles each `.bas` file to the same `zend_op_array` that PHP's own compiler produces from a `.php` file, and hands it to the Zend VM. From then on PHP cannot tell the difference: opcache caches it, the optimizer optimizes it, and the JIT compiles it to machine code.

You can watch this with opcache's debug output. `0x10000` dumps the opcodes as PASIC emitted them, `0x20000` after the optimizer:

```sh
./pasic-run -d opcache.enable_cli=1 -d opcache.file_update_protection=0 \
            -d opcache.opt_debug_level=0x20000 program.bas
```

(`file_update_protection=0` matters: opcache ignores files changed in the last two seconds, and then prints nothing.)

The listings below come from short excerpts of NIBBLES, compiled by PASIC on PHP 8.4. Calls into PASIC's runtime library appear as `pasic\runtime\…`; everything else is plain PHP.

### A FUNCTION is a PHP function

NIBBLES keeps an 80×50 "pixel" arena in an array of records and asks it whether a point is free:

```basic
DEFINT A-Z
CONST TRUE = -1
CONST FALSE = NOT TRUE

TYPE arenaType
    realRow     AS INTEGER
    acolor      AS INTEGER
    sister      AS INTEGER
END TYPE

DIM SHARED arena(1 TO 50, 1 TO 80) AS arenaType

FUNCTION PointIsThere (row, col, acolor)
    IF row <> 0 THEN
        IF arena(row, col).acolor <> acolor THEN
            PointIsThere = TRUE
        ELSE
            PointIsThere = FALSE
        END IF
    END IF
END FUNCTION
```

After opcache's optimizer, this is the PHP function `pasic\pointisthere`:

```
pasic\pointisthere:
     ; (lines=38, args=3, vars=4, tmps=2)
     ; (after optimizer)
0000 CV0($ROW%) = RECV 1
0001 CV1($COL%) = RECV 2
0002 CV2($ACOLOR%) = RECV 3
0003 T4 = TYPE_CHECK (long) CV0($ROW%)
0004 JMPNZ T4 0010
0005 INIT_FCALL 2 112 string("pasic\\runtime\\from_php")
     ...                                   ; the same check for COL% and ACOLOR%
0024 BIND_GLOBAL CV3($ARENA()) string("ARENA()")
0025 T4 = IS_NOT_EQUAL CV0($ROW%) int(0)
0026 JMPZ T4 0037
0027 INIT_FCALL 3 128 string("pasic\\runtime\\index")
0028 SEND_VAR CV3($ARENA()) 1
0029 SEND_VAR CV0($ROW%) 2
0030 SEND_VAR CV1($COL%) 3
0031 V5 = DO_ICALL
0032 T4 = FETCH_DIM_R CV3($ARENA()) V5
0033 T5 = FETCH_OBJ_R T4 string("acolor")
0034 T4 = IS_NOT_EQUAL CV2($ACOLOR%) T5
0035 JMPZ T4 0037
0036 RETURN int(-1)
0037 RETURN int(0)
```

What happened to the BASIC:

- **Variables keep their names, suffix and all.** `DEFINT A-Z` made `row` an `INTEGER`, so it is the compiled variable `$ROW%`. BASIC is case-insensitive, so names are upper case. An `INTEGER` is a 64-bit PHP `long` here, which gives Sammy a theoretical maximum length of 9,223,372,036,854,775,807.
- **The parameters are by reference**, as in QuickBASIC. Because PHP code can call `pasic\pointisthere()` too, with anything at all, ops 0003–0023 check that each argument is really an integer and convert it if not. From BASIC they always are, and the check is one `TYPE_CHECK` that the JIT handles in a couple of instructions.
- **`DIM SHARED` is a PHP global**, bound with `BIND_GLOBAL`, as `global $arena;` would be. Its name, `ARENA()`, is not a valid PHP identifier, so no PHP code can reach it by accident.
- **`arena(row, col)` with bounds `1 TO 50, 1 TO 80`** becomes one call to `pasic\runtime\index`, which checks the bounds (error 9, "Subscript out of range") and computes the flat offset, and then an ordinary `FETCH_DIM_R` on a PHP array.
- **`.acolor` is `FETCH_OBJ_R`.** A `TYPE` is a real PHP class, `pasic\arenaType`, so the field read is the same opcode as `$p->acolor` and uses the same inline property cache. ([Records in PHP](../extensions/records.md))
- **`CONST TRUE = -1` is gone**: constants are folded into the instructions as `int(-1)`.
- **The optimizer did the rest.** PASIC emits what the BASIC says: set the function's result variable to 0, assign `-1` or `0` in the branches, jump to the end, return the variable. opcache noticed that every path ends in that return and turned the assignments into `RETURN int(-1)` and `RETURN int(0)`. The result variable `$POINTISTHERE%` no longer exists. Microsoft's 1990 compiler did not do that.

### Drawing a half block

Sammy is drawn by `SUB Set`, which fakes 80×50 graphics in an 80×25 text screen with the half blocks `▀` (`CHR$(223)`) and `▄` (`CHR$(220)`) and clever colour choices. One branch of it:

```basic
LOCATE realRow, col
IF acolor > 7 THEN
    COLOR acolor, sisterColor
    PRINT CHR$(223);
END IF
```

```
0040 INIT_FCALL 3 128 string("pasic\\runtime\\locate")
0041 SEND_VAR CV3($REALROW%) 1
0042 SEND_VAR CV1($COL%) 2
0043 SEND_VAL int(-1) 3
0044 DO_ICALL
0045 T5 = IS_SMALLER int(7) CV2($ACOLOR%)
0046 JMPZ T5 0058
0047 INIT_FCALL 2 112 string("pasic\\runtime\\color")
0048 SEND_VAR CV2($ACOLOR%) 1
0049 SEND_VAR CV4($SISTERCOLOR%) 2
0050 DO_ICALL
0051 INIT_FCALL 1 96 string("pasic\\runtime\\chr")
0052 SEND_VAL int(223) 1
0053 V5 = DO_ICALL
0054 INIT_FCALL 2 112 string("pasic\\runtime\\print_string")
0055 SEND_VAL int(0) 1
0056 SEND_VAR V5 2
0057 DO_ICALL
0058 RETURN null
```

The comparison and the branch are the VM's own `IS_SMALLER` and `JMPZ` (`acolor > 7` is `7 < acolor`). The console statements are internal functions of the extension, called with `INIT_FCALL`/`DO_ICALL` like `strlen()`. They write into an emulated CGA text buffer, which is drawn to the terminal with ANSI escape sequences: 16 colours, CP437 converted to UTF-8, and the trailing `;` honoured so the cursor stays put. The `int(-1)` in op 0043 is the omitted third argument of `LOCATE`.

### GOSUB, PEEK and POKE

Before the game starts, NIBBLES switches off Caps Lock by poking the BIOS keyboard flags at `0000:0417`, and restores them on exit:

```basic
    GOSUB ClearKeyLocks
    ...
ClearKeyLocks:
    DEF SEG = 0                     ' Turn off CapLock, NumLock and ScrollLock
    KeyFlags = PEEK(1047)
    POKE 1047, &H0
    DEF SEG
    RETURN
```

```
0009 ASSIGN CV6($.gosub) array(...)            ; the GOSUB return stack
     ...
0029 ASSIGN_DIM CV6($.gosub) NEXT              ; GOSUB: push return site 0 ...
0030 OP_DATA int(0)
0031 JMP 0054                                  ; ... and jump to ClearKeyLocks
0032 ...                                       ; return site 0: the line after GOSUB
     ...
0054 INIT_FCALL 1 96 string("pasic\\runtime\\def_seg")
0055 SEND_VAL int(0) 1
0056 DO_ICALL
0057 INIT_FCALL 1 96 string("pasic\\runtime\\peek")
0058 SEND_VAL int(1047) 1
0059 V13 = DO_ICALL
0060 ASSIGN CV5($KEYFLAGS%) V13
0061 INIT_FCALL 2 112 string("pasic\\runtime\\poke")
0062 SEND_VAL int(1047) 1
0063 SEND_VAL int(0) 2
0064 DO_ICALL
0065 INIT_FCALL 1 96 string("pasic\\runtime\\def_seg")
0066 SEND_VAL int(-1) 1
0067 DO_ICALL
0068 INIT_FCALL 1 96 string("array_pop")        ; RETURN: pop the return site ...
0069 SEND_REF CV6($.gosub) 1
0070 V14 = DO_ICALL
0071 ASSIGN CV7($.site) V14
0072 SWITCH_LONG CV7($.site) 0: 0032, default: 0073   ; ... and jump back to it
0073 INIT_FCALL 1 96 string("pasic\\runtime\\raise")
0074 SEND_VAL int(3) 1                         ; error 3, RETURN without GOSUB
0075 DO_ICALL
```

PHP has no computed goto, so `GOSUB` pushes a small number for its return site onto a PHP array, and `RETURN` pops it and dispatches with `SWITCH_LONG`, the jump table PHP uses for a `switch` over integers. An empty stack is QuickBASIC's error 3.

`PEEK` and `POKE` go to a 1 MB emulated DOS memory, which starts with the keyboard flags at `0:0417` set the way a BIOS would (Num Lock on), so NIBBLES reads a plausible value, clears it, and puts it back on exit. Your real Caps Lock is not touched, and neither is anything else in your process's memory. (The same emulation runs the snippets of x86 machine code that other QBasic samples poke into an array and `CALL ABSOLUTE`: `MOV`, `INT 10h` and `RET`. Yes, really. See [console programs](../qbasic/console.md#memory-and-machine-code).)

### The delay loop, and why the snake is too fast

Finally, the line responsible for the `-TIMED` version. Inside `SUB PlayNibbles`, NIBBLES waits between moves with

```basic
FOR a# = 1 TO curSpeed: NEXT a#
```

After the optimizer (shown here in a `SUB` of its own, with `curSpeed` as its parameter):

```
0008 CV1($A#) = QM_ASSIGN float(1)
0009 CV2($.for_limit2) = CAST (double) CV0($CURSPEED%)
0010 T3 = IS_SMALLER CV2($.for_limit2) CV1($A#)
0011 JMPNZ T3 0014
0012 CV1($A#) = ADD CV1($A#) float(1)
0013 JMP 0010
```

`a#` is a `DOUBLE`, so it is a PHP `float`. The limit is evaluated once, as BASIC requires, into a hidden variable `$.for_limit2`. Each iteration is four opcodes, `IS_SMALLER`, `JMPNZ`, `ADD` and `JMP`, and the optimizer even merged PASIC's separate `ADD` and `ASSIGN` into one `ADD` straight into `$A#`. It does not delete the loop, though, and with the JIT on it becomes a few machine instructions per iteration. Sammy, therefore, runs at 2026 speed, and the programmer who wrote "calibrate the delay loop against `TIMER`" in 1990 was right, just not about this decade.

## The fine print

- PASIC changes nothing in `NIBBLES.BAS`. In [`snapshot` mode](../qbasic/console.md) (`-d pasic.console=snapshot`) it plays without a terminal, with keys from standard input and the screen printed as text.
- `NIBBLES.BAS` is copyright Microsoft Corporation and is downloaded from a third-party mirror by `fetch.sh`; it is not distributed with PASIC.
- No snakes were harmed in the compilation of this program. Several were harmed during the testing.
