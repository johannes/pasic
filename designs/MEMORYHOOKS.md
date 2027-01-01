# Memory hooks: PEEK and POKE mapped onto handlers

Status: design, not implemented. Relates to DESIGN.md sections 3.3 (capabilities), 5.3 (QuickBASIC sizes), 7 (procedures), 14.9 (console capability, DOS memory), 14.10 (graphics), 18.2 (PHP calls PASIC procedures), and 20.1 (host interface).

## Motivation

Old programs use `PEEK` and `POKE` for things that had no BASIC statement: switching off Caps Lock, flushing the keyboard buffer, reading the BIOS timer, finding out whether the display is colour, writing characters straight into text video memory, and setting pixels through `A000` in `SCREEN 13`. Today PASIC has a 1 MiB byte array with one special value (the keyboard flags at `0:0417`, for `MONEY.BAS` and `NIBBLES.BAS`). Everything else reads and writes plain bytes that nothing looks at, so such a program runs without errors but does nothing visible.

This design replaces the special case with **memory hooks**: address ranges whose `PEEK` and `POKE` go to handlers. PASIC installs a set of default hooks that give the common addresses their DOS meaning, on the console and graphics screen that PASIC already emulates. Programs (in BASIC) and their host (in PHP) can add their own hooks, replace defaults, or remove them. Examples:

- A program written for a memory-mapped device gets a BASIC or PHP emulation of that device.
- A test harness observes what a program pokes.
- A web page runs a program that writes to `B800` and renders the text screen as HTML.

## Summary

```basic
' BASIC: a FUNCTION answers PEEK, a SUB takes POKE, for a range of addresses
ON PEEK &HD000, 0 TO 15 CALL DevRead      ' FUNCTION DevRead% (offset&)
ON POKE &HD000, 0 TO 15 CALL DevWrite     ' SUB DevWrite (offset&, value%)
DEF SEG = &HD000
POKE 3, 42                                ' calls DevWrite 3, 42
PRINT PEEK(3)                             ' calls DevRead(3)
ON POKE &HD000, 0 TO 15 OFF               ' removes the POKE hook
```

```php
// PHP: the same, with any callable; null leaves that direction alone
PasicMemory::map(0xD000, 0, 15,
    peek: fn(int $offset): ?int => $device->read($offset),
    poke: fn(int $offset, int $value) => $device->write($offset, $value));
include 'program.bas';
```

| Form | Meaning |
|---|---|
| `ON PEEK seg, first TO last CALL name` | `PEEK` of the addresses `seg:first` to `seg:last` calls `FUNCTION name(offset)`; offset 0 is `seg:first` |
| `ON POKE seg, first TO last CALL name` | `POKE` of those addresses calls `SUB name(offset, value)` |
| `ON PEEK seg, first TO last OFF`, `ON POKE … OFF` | Removes the hook with exactly that range, a default one included |
| `ON PEEK DEFAULT`, `ON POKE DEFAULT` | Removes all hooks and installs the defaults again |
| `PasicMemory::map($seg, $first, $last, peek: …, poke: …)` | PHP: installs a hook with PHP callables |
| `PasicMemory::unmap($seg, $first, $last)`, `PasicMemory::unmap('name')` | PHP: removes a hook by range, or a default by name |
| `PasicMemory::reset()` | PHP: defaults only, and RAM cleared |
| `PasicMemory::peek($seg, $offset)`, `PasicMemory::poke($seg, $offset, $v)` | PHP: reads and writes memory as the program does, hooks included |
| `PasicMemory::hooks()` | PHP: the hooks, as `[name, first linear address, last, has peek, has poke]`, topmost first |

## The model

### Addresses

Hooks are ranges of **linear addresses** (`segment * 16 + offset`, 20 bits), as real-mode memory is. `0:0417` and `40:0017` are therefore the same byte. This also holds when a program reaches the keyboard flags through `DEF SEG = &H40`, which some do. A range is written as a segment and the first and last offsets (at most `&HFFFF`). The handler gets the offset from the range's start, not the segment:offset of the access, so a handler for `B800:0000–0F9F` sees 0 to 3999, however the program computed the address.

`PEEK` and `POKE` keep their current rules: an offset from -32768 to 65535, relative to `DEF SEG`, and a `POKE` value from 0 to 255 (otherwise error 5).

### Layers

Memory is a stack of layers:

1. **RAM** at the bottom: the 1 MiB byte array of today. Every address not covered by a hook is plain RAM.
2. **Default hooks** above it (below).
3. **Program and host hooks** on top, the most recently installed topmost.

An access goes to the topmost hook covering its address that has a handler for that direction. A hook may cover only `PEEK` or only `POKE`: the other direction passes through to the layers below. A PHP `peek` callable that returns `null` passes the access through as well. This makes "watch but do not change" hooks trivial.

**Handlers reach the layers below themselves.** While a handler runs, accesses to addresses in its own range skip it and everything above it. A `POKE` hook can therefore log a value and then `POKE` the same address to store it as before:

```basic
SUB Logged (offset&, value%)
    PRINT #9, "B800:"; HEX$(offset&); "="; value%
    DEF SEG = &HB800: POKE offset&, value%    ' reaches the default video hook
END SUB
```

`DEF SEG` changes inside a handler are restored when it returns. To the program, the handler call is part of the `PEEK` or `POKE`. An error in a handler is raised by that `PEEK` or `POKE` statement, so `ON ERROR` traps it as usual. `PEEK` results outside 0 to 255 are error 5.

### Hooks in BASIC

`ON PEEK` and `ON POKE` follow QuickBASIC's event-trap syntax (`ON KEY(n) GOSUB`), but call procedures, because a `PEEK` handler has to return a value:

- The `PEEK` handler is a `FUNCTION` with one numeric parameter, with a numeric result. The `POKE` handler is a `SUB` with two numeric parameters. Anything else is a compile error ("ON PEEK needs a FUNCTION with one numeric parameter"). `DEF FN` functions are not allowed.
- The range is evaluated when the statement runs, not at compile time, so a program can map an array's `VARSEG`.
- `ON PEEK …` is a statement like any other. A hook stays until `OFF`, `DEFAULT`, or the end of the request, including after the procedure that installed it has returned.
- The handler is referred to by name at compile time. So the check works on both backends, and the interpreter (`pasic --run`) runs hooks in BASIC. The IR passes the procedure as its PHP name (`pasic\devread`, section 18.2). On Zend that name is the callable. The interpreter looks the name up in its module's functions.

### Hooks in PHP

`PasicMemory` is a final class with static methods, next to `PasicArray` and `PasicRecord`, so that it cannot clash with a `TYPE Memory` (`pasic\Memory`) or a `FUNCTION`. Its state is the running request's memory, the same one the `.bas` files of the request use. It can be set up before the first `include` of a `.bas` file: the memory is created when it is first used, with the defaults installed. Callables are kept as `zend_fcall_info_cache`, with a reference held until the hook is removed or the request ends.

A PHP handler sees the same offsets and rules as a BASIC one. It may throw; the exception reaches the program as error 255 (section 15.1). PHP can also call `PasicMemory::peek` and `poke` itself, for example to read the text screen the program wrote. Those calls go through the hooks, as the program's do.

The interpreter has no PHP, so it has no `PasicMemory`.

### Defaults

The defaults are named hooks, installed when the memory is created and after `ON PEEK DEFAULT` or `PasicMemory::reset()`. A default that needs a capability the host lacks is not installed, and its addresses are RAM. Their `POKE` handlers, where a default has none, store to RAM, so values read back as written.

| Name | Range | `PEEK` | `POKE` | Used for |
|---|---|---|---|---|
| `bios.keyflags` | `0040:0017–0018` (`0:0417`) | RAM, initially Num Lock on (`&H20`) | RAM | Switching Caps/Num/Scroll Lock off and back (`MONEY.BAS`, `NIBBLES.BAS`), as today |
| `bios.keybuffer` | `0040:001A–003D` | Head and tail offsets: equal when no key is waiting; the buffer: the waiting keys | Setting the head to the tail discards waiting keys | `DEF SEG = 0: POKE 1050, PEEK(1052)`, the common way to flush the keyboard |
| `bios.video` | `0040:0049–0066`, `0040:0084` | From the console: mode (3, or the graphics mode), columns, page size, cursor position per page, cursor shape, CRTC port `&H3D4` (colour), rows − 1 | Ignored | Detecting colour (`PEEK(&H463) = &HB4` means mono) and the screen size |
| `bios.timer` | `0040:006C–0070` | Ticks since midnight, 18.2065 per second, from the clock; the midnight flag 0 | Ignored | Timing loops that watch the tick count |
| `bios.model` | `F000:FFFE` | `&HFC` (an AT) | Ignored | Machine checks |
| `video.text` | `B800:0000–7FFF` | Characters and attributes of the console's pages (`SCREEN(row, col[, 1])`) | Sets the character or attribute at that cell, as `PRINT` would with `LOCATE` and `COLOR`, without moving the cursor | Fast screen output, saving and restoring the screen |
| `video.mono` | `B000:0000–0FFF` | As `video.text`, page 0 | As `video.text` | Programs that pick `B000` when they think the display is mono |
| `video.vga` | `A000:0000–F9FF` | In `SCREEN 13`: the pixel's colour (`POINT`); otherwise RAM | In `SCREEN 13`: `PSET` with that colour; otherwise RAM | Pixel access in mode 13 |

Capabilities:

- `bios.keybuffer`, `bios.video`, `video.text` and `video.mono` need the console.
- `video.vga` needs graphics.
- The others exist everywhere.

The planar 16-colour modes (`SCREEN 7–9, 12`) and their `OUT` to the VGA ports stay out of scope: `OUT` is excluded (section 14.8), and without it plane memory has no meaning.

`CALL ABSOLUTE` fetches code through the same map, so code poked into a hook's range behaves as the hook defines. RAM is the normal case (`MONEY.BAS` pokes into `VARSEG` segments, which are RAM), and code fetched from RAM does not go through the hook dispatch.

## Availability: PEEK and POKE without the console

Today `PEEK`, `POKE`, `DEF SEG`, `VARPTR`, `VARSEG`, and `CALL ABSOLUTE` need the console capability. With hooks, memory is useful without a terminal: a web page can render `B800` as HTML, or emulate a device. This design therefore makes **memory a capability of every host**. On Zend it is available in every SAPI, and in the interpreter as well.

What depends on the console are only the defaults listed above, and `CALL ABSOLUTE`'s `INT 10h`, which raises error 5 without a console. This lifts a compile error, so no program that compiled before changes its meaning.

Decision to confirm: should a `video.text` without a console be an off-screen text buffer, the same 80×25 pages without a terminal? Then a web program could `POKE` into `B800` and PHP could read it back with `PasicMemory::peek`. This design proposes yes, as a later phase.

## Implementation

- **Runtime** (`src/runtime/console.cppm`, renamed to a `memory` module or split out of the console):
  - `DosMemory` gets a hook table: a vector of `{first, last, name, peek, poke, owner}` with type-erased handlers (`std::function<std::optional<int>(std::uint32_t)>`, `std::function<bool(std::uint32_t, int)>`), searched from the top.
  - A 1 MiB bitmap, or a 64-entry per-16-KiB summary, of "covered by some hook" keeps the plain-RAM path to one test, because programs like `MONEY.BAS` poke code bytes in loops.
  - The re-entrancy rule is a depth marker: while handler *i* runs, the search starts below *i* for addresses in *i*'s range.
  - The defaults are C++ handlers that reach the console and graphics through the host interface (`Console::screen_at`, a new `Console::put_cell`, `Graphics::point`/`pset`, the key queue's `flush` and `pending`).
- **IR**:
  - `RuntimeFn::MemoryMap` takes `(kind: 0 peek / 1 poke, segment, first, last, procedure name)`, with the name empty for `OFF`.
  - `RuntimeFn::MemoryDefaults` handles `ON PEEK DEFAULT`.
  - Lowering checks the handler's signature and requires nothing from the capabilities.
- **Parser**: `ON PEEK` / `ON POKE` join `parse_on` as their own branch, next to `ON ERROR` and the event list. `PEEK` and `POKE` are already reserved words.
- **Zend**:
  - The handler of a BASIC hook is `pasic\<name>`, called with `zend_call_known_function`. Its result is converted by the PHP-result rules (section 8.1).
  - A BASIC error inside the handler propagates as the PHP exception that carries BASIC errors today, so the calling statement's `ON ERROR` sees it.
  - `PasicMemory` is registered in `MINIT` and works on `state().dos`.
- **Interpreter**: `RuntimeFn::MemoryMap` stores the function's index. The handlers call back into `Interp::call` with a nested frame, as PHP-called procedures do on Zend.
- **Tests**:
  - Golden files for the defaults: keyboard flush, `B800` round trip with `SCREEN(row, col)`, timer ticks increasing, and `SCREEN 13` pixels through `A000`.
  - BASIC hooks with pass-through to RAM, and `OFF` / `DEFAULT`.
  - A PHP test with `PasicMemory::map` and `peek`.
  - `MONEY.BAS` and `NIBBLES.BAS` stay unchanged.

## Related routines that are not implemented

The hook table makes most of QuickBASIC's other memory and hardware routines possible. They are listed here with their place in the phases. Today all of them are compile errors (section 14.8).

### Variable-backed memory: VARPTR, VARSEG, SADD

Today `VARSEG` gives each variable a separate RAM segment that has nothing to do with its values. With hooks, `VARSEG(a%(0))` installs (once per array) a hook whose handlers read and write the array's elements as bytes:

- 2 bytes per `INTEGER` and 4 per `LONG` and `SINGLE`, little-endian.
- 8 bytes per `DOUBLE`.
- The layout `MKI$`/`MKL$`/`MKS$`/`MKD$` give, and the same one graphics `GET`/`PUT` already use.

A `POKE` into it is a read-modify-write of one element. On Zend the hook holds a reference to the array's zval. The interpreter keeps its slot. `ERASE` and `REDIM` drop the hook, and further access is RAM.

- `SADD(s$)` becomes possible in the same way: an offset into a hook over the string's bytes, in the default data segment. `POKE` separates the string and changes the variable. `VARPTR(s$)` points at a 4-byte descriptor (length, `SADD`), as in QuickBASIC.
- Records (`TYPE`) map their fields in declaration order, with `STRING * n` as n bytes, as `GET`/`PUT #` write them.
- Limit: an address stays valid only while the variable exists, as in QuickBASIC, where a string could move at any time.

This is what `BLOAD`/`BSAVE`, `CALL ABSOLUTE` code in arrays, and sprite files need, so it moves from "optional" to phase 2.

### BLOAD and BSAVE

- `BSAVE file$, offset, length` writes QuickBASIC's format: byte `&HFD`, then the segment, the offset, and the length as words, then the bytes read through the hook map.
- `BLOAD file$[, offset]` writes the bytes through the map, at the saved address or at `DEF SEG:offset`.
- Through the defaults this gives the classic uses:
  - `DEF SEG = &HB800: BSAVE "screen.bin", 0, 4000` saves the text screen.
  - `DEF SEG = &HA000: BLOAD "title.bin", 0` shows a `SCREEN 13` picture.
  - With variable-backed memory, `BLOAD "sprites.bin", VARPTR(s%(0))` fills a sprite array for `PUT`.
- Files go through PHP streams like `OPEN`, and `BSAVE` respects `ACCESS`-style permission errors.
- Phase 2.

### Ports: INP, OUT, WAIT

Ports are a second address space (16 bits), with the same machinery:

- In BASIC: `ON INP port [TO port] CALL Fn` and `ON OUT … CALL Sub`.
- In PHP: `PasicPorts::map()`.
- `WAIT port, and[, xor]` polls `INP` until the condition holds. Without a hook, the port reads 0, and `WAIT` raises error 5 instead of hanging.

The defaults cover the common idioms:

| Name | Ports | Meaning | Used for |
|---|---|---|---|
| `vga.dac` | `&H3C7`, `&H3C8`, `&H3C9` | The palette, as `PALETTE` sets it: `OUT &H3C8, n` then three `OUT &H3C9` of 0–63 set colour n; reads give it back | Palette effects in `SCREEN 13` (fades, cycling), very common |
| `vga.status` | `&H3DA` | Bit 3 (vertical retrace) is set once per 1/70 s of the clock: `WAIT &H3DA, 8` sleeps until the next frame | Smooth animation; today such a loop would busy-wait |
| `keyboard` | `&H60`, `&H64` | The scan code of the last key from the console's key queue, with a release code (`+ &H80`) after it, since terminals report no key releases | Games that read `INP(&H60)` |
| `speaker` | `&H42`, `&H43`, `&H61` | PIT channel 2 and the speaker gate, mapped onto `SOUND` with the programmed frequency | Sound by ports |
| `crtc` | `&H3D4`, `&H3D5` | The cursor's shape and position registers, onto `LOCATE` | Hiding the cursor |

- The console and graphics defaults need those capabilities.
- The rest (`&H201` joystick, serial ports, the printer port) have no hook by default and read 0 (`&HFF` for the printer port, "not present").
- Phase 3.

### CALL INTERRUPT and CALL INTERRUPTX

- Interrupts get hooks as well: `ON INTERRUPT n CALL Sub` and `PasicMemory::interrupt(n, callable)`.
- The handler receives the registers as a `RegType`/`RegTypeX` record, or a PHP array, and changes them. `RegType` is the `TYPE` from QuickBASIC's `QB.BI`: programs `$INCLUDE` it, or PASIC could provide it.
- `CALL ABSOLUTE`'s `INT` instruction uses the same table, so its current `INT 10h` code becomes a default hook. The defaults, by priority:
  - **`INT 33h` (mouse):** functions 0–4 and 7–8: reset, show, hide, position and buttons, limits. This is the most common reason QuickBASIC programs call interrupts. The terminal reports the mouse with xterm mouse tracking (SGR mode 1006), which the console would switch on at the first `INT 33h`. In graphics modes the position is scaled to the mode's pixels.
  - **`INT 10h` (video):** 02h/03h (cursor), 06h/07h (scroll, as today), 08h/09h (character at the cursor), 00h/0Fh (set and get the mode, mapped to `SCREEN`).
  - **`INT 21h` (DOS):** 2Ah/2Ch (date and time), 30h (version: 6.22), 47h (current directory), 4Eh/4Fh (find first/next, onto `FILES`' directory listing), 36h (free disk space).
  - **`INT 16h` (keyboard):** 00h/01h/02h (read, peek, shift flags), onto the console's key queue and `bios.keyflags`.
- `INTERRUPTX`'s segment registers select memory through the hook map as usual.
- Phase 3. `INT 33h` alone could come earlier, because it is the most requested.

### CALL ABSOLUTE: an x86 interpreter

`CALL ABSOLUTE` runs machine code that a program pokes into memory, usually into an integer array. Today PASIC decodes a handful of instructions (`MOV` with immediates, `INT 10h` scrolling, `RET`). That is enough for `MONEY.BAS`, but not for the mouse, sound, and fast-screen routines that circulated among QuickBASIC programmers. This design adds a real-mode x86 interpreter, switched on with a php.ini setting.

#### The setting

| Setting | Values | Default |
|---|---|---|
| `pasic.x86` | `off`: `CALL ABSOLUTE` is error 5 · `subset`: today's decoder · `full`: the interpreter | `subset` |
| `pasic.x86_max_instructions` | Instructions per `CALL ABSOLUTE`, then error 5 ("x86 code did not return"); 0: no limit | 100000000 |

- Both are `PHP_INI_SYSTEM | PHP_INI_PERDIR`, so a server's administrator decides, not the program (`ini_set()` cannot change them).
- The interpreter is memory-safe, because every address is masked into the emulated 1 MiB. But it is a large piece of code that runs bytes a program supplies, and the setting keeps it off unless wanted.
- `subset` stays the default because it is what `MONEY.BAS` and `NIBBLES.BAS` need.
- The setting is read when `CALL ABSOLUTE` runs, not when the program is compiled, so opcache is not affected.
- The IR interpreter takes `pasic --run --x86=full`.
- `PasicMemory::x86()` tells PHP code which mode is active.

#### What it emulates

- **CPU:** an 80386 in real mode, which covers what QuickBASIC-era code uses:
  - All 8086/8088 instructions: the string instructions with `REP`, `MUL`/`DIV` (a divide error is `INT 0`, which by default raises error 11), the BCD adjustments, `XLAT`, and `LOOP`/`JCXZ`.
  - The 80186/286 additions: `PUSHA`/`POPA`, `ENTER`/`LEAVE`, `BOUND`, immediate forms of `IMUL`, `PUSH` and the shifts.
  - The 386 in real mode: the `66h`/`67h` operand and address size prefixes, the 32-bit registers, `FS`/`GS`, `MOVZX`/`MOVSX`, `SETcc`, the bit instructions, `SHLD`/`SHRD`, and near `Jcc` with 16/32-bit displacements.
  - Flags are computed exactly, including `AF` and the undefined-but-deterministic ones as a 386 sets them.
  - No cycle timing.
- **Not emulated** (error 5 with the opcode and address in `ERR$`):
  - Protected mode: `LGDT`, `MOV CR0`, and the like.
  - `HLT` with interrupts off, which on a real machine would hang. (`CLI`/`STI` are accepted and only set the flag.)
  - The FPU (`D8h`–`DFh`, `WAIT`) could come later. Hand-written QuickBASIC routines rarely use it, because QuickBASIC's own floating point went through its emulator.
- **Memory:** every access, instruction fetches included, goes through the hook map. So code that writes to `B800` or `A000` changes the screen through the defaults, and self-modifying code works. `A20` is off: addresses wrap at 1 MiB, as on an 8086.
- **I/O:** `IN`/`OUT` (also `INS`/`OUTS`) go to the port hooks.
- **Interrupts:** `INT n` and `INTO` look at the interrupt vector at `0:n*4` first:
  - If the program (or the code) has set the vector into RAM, the interpreter jumps there, as the CPU would: `PUSHF`, far call, `IRET` returns.
  - Otherwise `n` goes to the interrupt hooks (`INT 10h`, `16h`, `21h`, `33h`, … defaults).
  - With no hook, it is error 5.
  - The vectors initially point at a ROM stub in `F000`, which the interpreter recognises as "use the hook".
  - Hardware interrupts (the timer's `INT 8`/`1Ch`, the keyboard's `INT 9`) are not delivered. Code that installs a timer handler and returns expects it to be called later, while BASIC runs, and PASIC has no such "later". Such code installs its handler and nothing happens, and the docs say so.

#### The calling convention

QuickBASIC's `CALL ABSOLUTE ([args,] offset%)` far-calls `DEF SEG:offset` with the arguments pushed left to right. PASIC reproduces it so that existing code finds its arguments at `[BP+6]` and up:

- Arguments are passed **by reference**, as QuickBASIC does: each argument is a near offset in the default data segment (`DGROUP`, `&H1000`), where the value was copied before the call. After `RETF`, the values are copied back into the variables (copy-in/copy-out, as the IR interpreter already does for array elements). Numbers use their QuickBASIC sizes: 2 bytes for `%`, 4 for `&` and `!`, 8 for `#`.
  - Strings get a 4-byte descriptor (length, offset), with the bytes copied behind it. Code may change the bytes but not the length.
  - Arrays and records passed with `VARPTR`/`VARSEG` need no copy: they are variable-backed memory (above).
  - `BYVAL` arguments (`CALL ABSOLUTE (BYVAL x%, …)`) push the value itself.
- **Registers** on entry:
  - `CS:IP` = `DEF SEG:offset`.
  - `DS` = `ES` = `SS` = `DGROUP`.
  - `SP` points at a 4 KiB stack at the top of `DGROUP`, holding the arguments and a return address that points at a stop marker in `F000`.
  - The other registers are 0.
  - When the code returns to the marker (`RETF`, or `RETF n` that also removes the arguments), the call ends. An unbalanced stack is fine.
- `CALL ABSOLUTE` never touches PHP's or PASIC's own memory: the emulated 1 MiB is all there is. `DGROUP` shows the copied arguments and whatever the program `POKE`d there, not the program's other variables.

#### Limits and safety

- The instruction budget (`pasic.x86_max_instructions`) stops endless loops.
- Every 65536 instructions the interpreter also checks PHP's `EG(vm_interrupt)`, so `max_execution_time` and signals (Ctrl+C) work during long code.
- A `WAIT` on `vga.status` or a busy loop on `bios.timer` advances with the clock, as on a real machine, so code that waits for a retrace or a tick terminates.

#### Implementation

- A new module `pasic.x86` in `src/runtime/x86.cppm`, independent of PHP, so that both backends use it.
  - A `Cpu` struct (registers, segments, flags).
  - A decoder loop over a 256-entry opcode table, plus the `0Fh` table, with shared ModR/M decoding.
  - A `Bus` interface for memory, ports, and interrupts, which the hook tables implement.
  - Written in the project's C++20 style, about 3000 lines.
- Existing emulators were considered:
  - libx86emu: permissive license, but 16/32-bit protected-mode baggage and its own memory model.
  - 8086tiny: MIT, but 8086 only and written for size.
  - Unicorn: GPL and built on QEMU, too heavy for a PHP extension.
  - The instruction set is stable and well-specified, and its own code fits the hook `Bus` without adapters.
- The current `subset` decoder stays, for `pasic.x86=subset`.
- **Testing:** the per-instruction test suites of the SingleStepTests project (JSON files with the state before and after each instruction, for the 8088 and 80286, MIT licensed) are fetched like the QBasic samples (`tests/x86/fetch.sh`) and replayed against `Cpu`. Golden BASIC tests cover:
  - The calling convention: arguments in and out, `BYVAL`, strings.
  - `INT 33h` through hooks.
  - Writing to `B800` from code.
  - The instruction limit.
  - `pasic.x86=off` / `subset` / `full`.
- **Documentation:**
  - The console page's "Memory" section gets the setting and the calling convention.
  - DESIGN.md §14.9 replaces its subset paragraph.

The code hook proposed earlier (`ON ABSOLUTE CALL Sub`, recognising known routines by their bytes) is no longer needed for most programs. It remains useful for one case: replacing a routine with a native PHP one even when the interpreter could run it, for example on hosts where `pasic.x86=full` is not allowed. It stays, with lower priority.

### SETMEM, ERDEV, ERDEV$

These need no hooks. They only lose their compile error:

- `SETMEM(n)` returns a fixed far-heap size (the value `FRE(-1)` gives) and changes nothing.
- `ERDEV` returns 0 and `ERDEV$` returns `""`. DOS device errors cannot happen; PHP stream errors raise the usual error numbers.

That keeps programs running that only call them for bookkeeping. Phase 1, because they are cheap.

### Staying out

- `OPEN "COM1:"` and `IOCTL`/`IOCTL$` are devices, not memory. They would be stream wrappers, not hooks.
- `CALLS` and `DECLARE … CDECL`/`ALIAS`/`BYVAL` would need a foreign-call interface. PHP functions play that role.
- QuickBASIC 7 (PDS) routines (`SSEG`, `SSEGADD`, `STRPTR`, `STACK`, far strings) are outside PASIC's QuickBASIC 4.5 target.

## Phases

1. The hook table, BASIC `ON PEEK`/`ON POKE`, and `PasicMemory`.
   - Defaults equal to today (`bios.keyflags` and RAM), plus `bios.timer` and `bios.model`.
   - Memory available without the console.
   - `SETMEM`, `ERDEV`, `ERDEV$` without errors.
2. More defaults and the routines built on them:
   - The console and graphics defaults: `bios.keybuffer`, `bios.video`, `video.text`, `video.mono`, `video.vga`.
   - Variable-backed memory (`VARPTR`, `VARSEG`, `SADD`).
   - `BLOAD` and `BSAVE`.
3. Ports and interrupts:
   - Port hooks (`INP`, `OUT`, `WAIT`) with their defaults.
   - Interrupt hooks (`CALL INTERRUPT[X]`, `INT` in `CALL ABSOLUTE`) with the mouse, video, DOS, and keyboard defaults.
4. The x86 interpreter: `pasic.x86` and `pasic.x86_max_instructions`, the calling convention, the SingleStepTests suite. It builds on all of phase 1 to 3: the memory, port, and interrupt hooks are its bus.
5. Optional:
   - `video.text` as an off-screen buffer without a console.
   - The `CALL ABSOLUTE` code hook.
   - The x87 FPU.

## Open questions

1. Syntax: `ON PEEK … CALL name` (proposed; QuickBASIC-like, no new reserved word), or a new `MEMORY MAP` statement. An argument for the latter: `ON` usually means an event that interrupts the program, while a hook runs inside the access.
2. Should a `PEEK` handler also get the segment and offset the program used, so it can tell `0:0417` from `40:0017`? Proposed: no. Real hardware cannot tell them apart either.
3. Default of `pasic.x86`: `subset` (proposed, the smallest attack surface that runs today's programs) or `full` in the CLI only, where the administrator is the user.
4. Whether `PasicMemory::map` should also accept an object with `peek`/`poke` methods, an interface `PasicMemoryDevice`, for devices with state. Proposed: closures are enough, since `$device->read(...)` is a first-class callable.
