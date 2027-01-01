# Console programs

Many QuickBASIC programs draw on the 80×25 text screen and read the keyboard directly. PASIC supports these programs in the **PHP command line** (`php program.bas`). On a web server the statements below are compile errors, for example:

```
CLS needs the console capability (PHP CLI only, see pasic.console)
```

QBasic's `MONEY.BAS` and `NIBBLES.BAS` run unchanged ([NIBBLES on the Zend VM](../examples/nibbles.md) shows it, with the opcodes).

## What is available

| Group | Statements and functions |
|---|---|
| Screen | `CLS [0 | 2]`, `LOCATE [row][, col][, cursor]`, `COLOR [fg][, bg]`, `VIEW PRINT [top TO bottom]`, `WIDTH 80, 25`, `SCREEN 0`, `CSRLIN`, `POS(0)`, `SCREEN(row, col[, 1])` (the character code, or with 1 its colour attribute) |
| Keyboard | `INKEY$`: characters, and `CHR$(0)` + scan code for the cursor keys, Home, End, PgUp, PgDn, Ins, Del, F1–F10, and Shift+Tab |
| Sound | `PLAY` with the whole music macro language (notes, `N`, `O`, `<`, `>`, `L`, `P`, `T`, dots, `MN`/`ML`/`MS`, `MF`/`MB`), `PLAY(n)`, `SOUND freq, duration`, `BEEP` |
| Printer | `LPRINT`, `LPRINT USING`, `WIDTH LPRINT n`, `LPOS(n)` |
| Memory | `DEF SEG`, `PEEK`, `POKE`, `VARSEG`, `VARPTR`, `CALL ABSOLUTE` (a small subset, below) |

The screen holds CP437 characters with colour attributes. `PRINT` goes to the screen once the program uses a console statement; before that, output is a plain text stream. Printing into column 80 of the last line does not scroll, as on the PC.

## Differences from DOS

### How the screen is shown

The `pasic.console` ini setting chooses:

| Value | Meaning |
|---|---|
| `auto` (default) | `ansi` when standard output is a terminal, otherwise `snapshot` |
| `ansi` | The screen is drawn in the terminal's alternate screen with ANSI escape sequences, CP437 converted to UTF-8 and the 16 CGA colours mapped to ANSI colours. The keyboard is read in raw mode. The terminal is restored at the end, also after a fatal error or Ctrl-C. |
| `snapshot` | Nothing is drawn. The screen's text is printed each time `INKEY$` returns a key and at the end. Keys are read from standard input, and the program ends when the input ends. This makes console programs testable. |
| `off` | No console: the statements on this page are compile errors. |

The terminal should be at least 80×25 and use a font that has the box-drawing characters.

### Sound

Sound is a square wave, as from the PC speaker. `PLAY` in the foreground (`MF`) waits until the notes have played; in the background (`MB`) it queues up to 32 notes, as QuickBASIC did. Music settings carry over from one `PLAY` to the next.

The `pasic.audio` ini setting chooses where sound goes:

| Value | Meaning |
|---|---|
| `auto` (default) | The sound card when the console draws on a terminal, otherwise nothing |
| `device` | The sound card (PipeWire, PulseAudio, ALSA, CoreAudio, WASAPI, …) |
| `off` | Nothing |
| `name.wav` | Recorded to a WAV file |

In `snapshot` mode music takes no time, so runs are reproducible, and `PLAY(n)` is always 0.

`PLAY` strings can use `X` + `VARPTR$(s$)` to play another string and `=` + `VARPTR$(n)` for a number, as in `PLAY "T=" + VARPTR$(tempo%) + "X" + VARPTR$(tune$)`. `VARPTR$` passes the variable's current value instead of its address, which gives the same result here.

### Printer

`LPRINT` appends to the file or stream named by the `pasic.lpt1` ini setting, for example `-d pasic.lpt1=printer.txt` or `-d pasic.lpt1=php://stderr`. Without that setting there is no printer, and `LPRINT` raises error 25 (`Device fault`), which programs usually trap.

`LPOS(n)` is the printer's column, counted from 1; `n` is ignored, as there is only `LPT1:`. `WIDTH LPRINT n` breaks longer lines at `n` characters from then on, and `WIDTH LPRINT 255` turns that off. Until the first `WIDTH LPRINT`, lines are not broken, but a number that does not fit into 80 columns starts a new line.

### Memory and machine code

There is no DOS memory. PASIC emulates just enough for common tricks:

- `PEEK` and `POKE` work on a 1 MB emulated memory, relative to `DEF SEG`. The BIOS keyboard flags at `0:0417` exist (for example to switch Caps Lock off).
- `VARSEG` and `VARPTR` give each variable an emulated address of its own.
- `CALL ABSOLUTE` runs a tiny subset of x86 code: `MOV` with constants, `INT 10h` functions 02h (set cursor) and 06h/07h (scroll a window), and `RET`/`RETF`. This covers the scroll routines that QBasic's sample programs poke into an array. Anything else is error 5.

`SCREEN` with a graphics mode draws into a PHP image instead of the console: see [Graphics](graphics.md). The console keeps showing text; `PRINT` never draws into the image.
