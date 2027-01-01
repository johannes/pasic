# Graphics: SCREEN modes drawing into GD images

Status: implemented in 0.3.0, except the terminal display (phase 3, below). Relates to DESIGN.md sections 3.3 (capabilities), 9 (`@` values), 14.8 (excluded features, which this partly lifts), 14.9 (console capability), 20.1 (host interface), and designs/RECORDCLASSES.md (PHP objects owned by the runtime).

## Motivation

QuickBASIC's graphics statements (`SCREEN 12`, `LINE`, `CIRCLE`, `PAINT`, `DRAW`, …) are among the best-known parts of the language, and many classic programs use them. On a 2026 PHP host, the natural canvas for them is an image that PHP can process: the GD extension's `GdImage`. A program draws with BASIC statements, hands the image to PHP for anything BASIC cannot do (`imagestring()` with a TrueType font, `imagecopyresampled()`, `imagepng()` to a file or a browser), and keeps drawing with BASIC afterwards, on the same image.

Unlike the text screen, drawing into an image needs no terminal: it works in the CLI and behind a web server alike. A web page can draw a chart with `LINE` and `CIRCLE` and send it with `\IMAGEPNG`.

## Summary

```basic
SCREEN 12                                 ' 640×480, 16 colours: a new GD palette image
LINE (0, 0)-(639, 479), 1, BF             ' blue background
CIRCLE (320, 240), 100, 14                ' yellow circle
PAINT (320, 240), 4, 14                   ' filled red up to the yellow border

img@ = IMAGE@                             ' the GdImage BASIC draws into (the same object)
\IMAGESTRING(img@, 5, 270, 232, "PASIC", 15)   ' PHP draws into it as well
LINE (220, 140)-(420, 340), 15, B         ' BASIC keeps drawing; POINT sees PHP's pixels

\HEADER("Content-Type: image/png")
\IMAGEPNG(img@)
```

| Form | Meaning |
|---|---|
| `SCREEN mode [, colorswitch] [, apage] [, vpage]` | Selects a graphics mode: creates one GD palette image per page, of the mode's size |
| `IMAGE@`, `IMAGE@(page)` | PASIC extension: the `GdImage` of the active page (or of `page`), as an `@` value |
| `SCREEN IMAGE img@` | PASIC extension: draw into an existing `GdImage` of any size |
| `PSET`, `PRESET`, `LINE`, `CIRCLE`, `PAINT`, `DRAW`, `POINT`, `PMAP`, `VIEW`, `WINDOW`, `PALETTE`, `PALETTE USING`, `COLOR`, `CLS`, `GET`/`PUT` (graphics), `PCOPY` | QuickBASIC's drawing statements and functions, drawing into the image |
| `IPRINT [[STEP](x, y),] [USING format$;] expressions` | PASIC extension: text drawn into the image, formatted as `PRINT` formats it |

`PRINT`, `LOCATE` and text `COLOR` keep going to the console (or the output stream) in every mode; they never draw into the image. Text in the image is `IPRINT`'s job.

## The canvas is the GdImage

The image is the only frame buffer: BASIC writes its pixels into the `GdImage`, and reads them back from it (`POINT`, `PAINT`, `GET`, `PUT … XOR`). There is no shadow copy to keep in sync. Whatever PHP draws in between is what BASIC sees next, and the other way round.

- **Palette images.** Every QuickBASIC mode is indexed (2, 4, 16 or 256 colours), so `SCREEN` creates a GD *palette* image (`imagecreate()`), and a colour attribute is a palette index. The palette is preset with the mode's colours (`colorsTotal` = 2, 4, 16, or 256). `PALETTE attribute, colour` changes the palette entry, which recolours every pixel of that attribute at once, as on a VGA card. `imagepng()` writes an indexed PNG.
- **PHP's colours.** PHP may draw with any index (`imagestring($img, 5, 0, 0, "x", 14)`) or allocate further colours (`imagecolorallocate()`, possible while `colorsTotal` < 256; in SCREEN 13 the palette is full, so PHP uses `imagecolorclosest()` or indexes). `POINT` returns whatever index is there, including PHP-allocated ones.
- **Same object, not a copy.** `IMAGE@` returns the runtime's own `GdImage` object (its reference count goes up). There is nothing to "write back": PHP and BASIC share it.
- **Lifetime.** The runtime holds a reference to each page's image. `SCREEN` with another mode (or `SCREEN 0`) drops these references and creates new images; an image PHP still holds stays valid, but is no longer drawn into. All references are released at the end of the request. (PHP 8's `imagedestroy()` does nothing, so PHP cannot pull the image out from under BASIC.)
- **True-colour images.** If PHP converts the image (`imagepalettetotruecolor()`), BASIC keeps drawing: an attribute is written as its current palette RGB, `POINT` returns the attribute of the closest palette colour, and `PALETTE` no longer changes pixels already drawn. Functions that return a *new* image (`imagescale()`, `imagecrop()`, `imagerotate()`) leave BASIC's image as it was.

## Modes

| Mode | Size | Colours (attributes) | `IPRINT` font | Pages |
|---|---|---|---|---|
| 1 | 320×200 | 4 of 16 (CGA palettes 0/1) | 8×8 | 1 |
| 2 | 640×200 | 2 | 8×8 | 1 |
| 7 | 320×200 | 16 | 8×8 | 8 |
| 8 | 640×200 | 16 | 8×8 | 4 |
| 9 | 640×350 | 16 of 64 | 8×14 | 2 |
| 11 | 640×480 | 2 of 256K | 8×16 | 1 |
| 12 | 640×480 | 16 of 256K | 8×16 | 1 |
| 13 | 320×200 | 256 of 256K | 8×8 | 1 |

Mode 10 (monochrome EGA with blinking attributes) is not supported: an image cannot blink. `SCREEN 10` raises error 5, as do modes 3 and 4, which QuickBASIC only has on Hercules and Olivetti cards.

Default palettes are those of the BIOS: the 16 EGA colours for modes 7–9 and 12, CGA palette 1 (cyan, magenta, white) for mode 1, and the VGA default 256-colour palette for mode 13 (16 EGA colours, 16 greys, the 216-entry hue table, 8 black). `PALETTE` takes QuickBASIC's colour values: 0–63 EGA colours in mode 9, `65536 * blue + 256 * green + red` with 0–63 components in modes 11–13. Colours are scaled to 8 bits for GD (`c * 255 / 63`).

`COLOR` follows QuickBASIC per mode. In a graphics mode it sets the drawing colours only; the console's text colours stay as they were: `COLOR background, palette` in mode 1, `COLOR foreground, background` in modes 7–9 (background is an attribute), `COLOR foreground` in modes 12 and 13. The foreground is the default colour of the drawing statements; `CLS` fills the viewport with the background (attribute 0 in modes 12 and 13).

Invalid modes, attributes out of range, and drawing statements in `SCREEN 0` raise error 5 (`Illegal function call`), as in QuickBASIC.

## Statements and functions

All of them follow QuickBASIC 4.5's syntax and pixel results. The algorithms (Bresenham lines, QuickBASIC's circle and arc stepping, `PAINT`'s scan-line fill with border colour, `DRAW`'s turtle) are implemented in the runtime library, not with GD's drawing functions: GD's anti-aliasing, thickness, brushes and its own ellipse algorithm would give different pixels, and `PAINT` with a border colour, `LINE` styles, and `PUT … XOR` have no GD equivalent.

| Statement | Notes |
|---|---|
| `PSET [STEP](x, y) [, colour]`, `PRESET …` | `PRESET` defaults to the background |
| `LINE [[STEP](x1, y1)]-[STEP](x2, y2) [, [colour] [, [B \| BF] [, style%]]]` | 16-bit line style; `B`/`BF` box and filled box |
| `CIRCLE [STEP](x, y), r [, [colour] [, [start] [, [end] [, aspect]]]]` | Arcs; negative angles draw radii; default aspect `4/3 × height/width` of the mode |
| `PAINT [STEP](x, y) [, [paint] [, [border] [, background$]]]` | Solid colour or a tile pattern string (one byte per plane and row in modes 7–9, 12; packed pixels otherwise). `background$` is accepted and not needed: the fill stops at the border colour only |
| `DRAW string$` | `U D L R E F G H M B N A TA C P S`, and `X` and `=` with `VARPTR$` (by value: `rt::expand_varptr`) |
| `POINT(x, y)`, `POINT(n)` | Attribute at a point (-1 outside the viewport); graphics cursor coordinates |
| `PMAP(c, n)` | Physical ↔ logical coordinates |
| `VIEW [[SCREEN] (x1, y1)-(x2, y2) [, [fill] [, border]]]` | Viewport and clipping |
| `WINDOW [[SCREEN] (x1, y1)-(x2, y2)]` | Logical coordinates (y upward without `SCREEN`) |
| `PALETTE [attribute, colour]`, `PALETTE USING array(index)` | Sets palette entries of the image; `PALETTE` alone restores the defaults |
| `GET [STEP](x1, y1)-[STEP](x2, y2), array[(index)]` | Stores QuickBASIC's layout (a word with the width in bits, a word with the height, then the rows: packed pixels, or one line per plane in modes 7–9 and 12; 32 bits per pixel on a true-colour image), so the usual array-size formulas still hold. Numeric arrays only: the bytes go into the elements as `MKI$`/`MKL$`/`MKS$`/`MKD$` would write them |
| `PUT [STEP](x, y), array[(index)] [, PSET \| PRESET \| AND \| OR \| XOR]` | `XOR` is the default, as in QuickBASIC |
| `PCOPY source, destination` | Copies one page's pixels to another |

The parser tells graphics `GET`/`PUT` from file `GET`/`PUT` by what follows the keyword: `#`/a file number, or `(`/`STEP`.

The graphics cursor (the "last point referenced" for `STEP`, `DRAW`, and `POINT(n)`) and `DRAW`'s state (angle, scale, colour) are runtime state, reset by `SCREEN`.

## IMAGE@

`IMAGE@` is an intrinsic of type `@`, like `ARRAY@`. Without an argument it returns the active page's image (where drawing goes, not the visible page); `IMAGE@(page)` returns another page's. Outside a graphics mode it raises error 5. Its result is a `GdImage` object, so every PHP image function takes it:

```basic
\IMAGEPNG(IMAGE@, "frame" + LTRIM$(STR$(n%)) + ".png")
thumb@ = \IMAGESCALE@(IMAGE@, 160)
\IMAGEFILTER(IMAGE@, \IMG_FILTER_GRAYSCALE)   ' in place; BASIC keeps drawing on it
```

## IPRINT

`IPRINT` draws text into the image. It takes what `PRINT` takes, and formats it exactly as `PRINT` does (number spacing, `;` and `,` with 14-column zones, `USING`, `TAB`, `SPC`), then draws the characters in the current foreground colour:

```basic
SCREEN 12
COLOR 14
IPRINT (8, 8), "Score:"; score%          ' at pixel (8, 8): top left of the first cell
IPRINT "Level"; level%                   ' the next line, at the same x
IPRINT STEP(16, 0), USING "##.#"; t#     ' relative to where the last IPRINT ended
\IMAGEPNG(IMAGE@, "frame.png")
```

- **Position.** `(x, y)` is the top-left corner of the first character cell, in the coordinates of `PSET` (so `WINDOW` and `VIEW` apply to the position; the glyphs themselves are always upright and in pixels). `STEP(dx, dy)` is relative to the text position. Without a position, `IPRINT` continues where the last one left off: after a trailing `;` or `,` on the same line, otherwise at the start of the next line (one cell height down, at the `x` of the line's first `IPRINT`). `SCREEN` resets the position to (0, 0).
- **Pixels.** Only the glyphs' set pixels are drawn, in the foreground colour; the background shows through, as with PHP's `imagestring()`. There is no opaque form: a program that wants a background draws a `LINE … BF` first. Text is clipped to the viewport; it does not wrap or scroll. `CLS` moves the text position to the viewport's top-left corner.
- **Font.** CP437, so `CHR$(219)`, box drawing and the other DOS characters work as on the text screen. The cell size is the mode's (table above); on a `SCREEN IMAGE` image it is 8×16. `IPRINT` does not change the graphics cursor of `PSET` and `DRAW`.
- **Console.** `IPRINT` needs only the graphics capability: it works on web requests, where `PRINT` writes the page's HTML.

### The font

PASIC draws its own font rather than shipping one. The glyphs that define the DOS look are not under a licence that fits a BSD-3-Clause project: the VGA ROM font (FreeBSD's `vgarom-*.hex`, converted from syscons) carries no licence at all, and the faithful recreations are CC BY-SA, GPL, or OFL with conditions on redistribution. The public-domain fonts that exist (Unscii, Modern DOS) lack the 8×14 size, and do not look like the PC.

The PASIC font is part of the source tree and under PASIC's licence:

- All 256 glyphs are text art in `src/runtime/font.cpp`, in two masters, 8×8 and 8×16: a line `XX name` with the code, then one row of `.` and `#` per pixel row. The art is parsed into bitmaps on first use; there is no build step.
- Letters, digits, punctuation, Greek and mathematical symbols (`E0`–`FF`), and the symbols `01`–`1F` are drawn in the PC's style (two-pixel vertical strokes, true descenders) but not copied from IBM's bitmaps. Accented letters were composed from their base letters, and the shades, box drawing (`B3`–`DA`) and block elements from rules, by a one-off authoring script; only the resulting art is kept, and it is edited by hand from now on.
- The 8×14 font is the 8×16 master without its first and last row, so the 8×16 glyphs keep those rows empty, except where a glyph must reach the next cell (box drawing, blocks, shades, the integral halves `F4`/`F5`).

## SCREEN IMAGE

QuickBASIC's modes have fixed sizes; a web chart usually does not. `SCREEN IMAGE img@` makes an existing `GdImage` the screen: any size, created by PHP (`imagecreate()`, `imagecreatetruecolor()`, `imagecreatefrompng()`). Drawing statements, `VIEW`, `WINDOW` and `PMAP` then work on it, with one page and no text cells.

- On a palette image, colours are palette indexes (0–255), as in the QuickBASIC modes. `PALETTE attribute, &HRRGGBB` changes an entry (and adds it, if it is past the image's last one). The default foreground and background are the entries closest to white and black.
- On a true-colour image, a colour is GD's colour value (`&H00RRGGBB`, alpha in bits 24–30, as `imagecolorallocate()` returns it), and `POINT` returns it. `PALETTE` raises error 5. The default foreground is white, the background black.
- The image stays PHP's: `SCREEN` with a mode number or `SCREEN 0` stops drawing into it, but does not destroy it.

## Capability

Graphics is a new capability, next to `console` (DESIGN.md section 3.3): `LowerOptions::graphics`. The drawing statements, `IPRINT`, `POINT`, `PMAP` and `IMAGE@` compile only where it is present; elsewhere they are compile errors (`PSET needs the graphics capability (the PHP gd extension)`), as console statements are without a console. `SCREEN`, `COLOR` and `CLS` compile with either capability, and choose at run time.

- The Zend host provides it when the `gd` extension is loaded, in every SAPI. The pasic module lists `gd` as an optional dependency (`ZEND_MOD_OPTIONAL("gd")`), so gd is started first when both are loaded.
- `COLOR` and `CLS` belong to both capabilities: in a graphics mode they act on the graphics screen only (`CLS` clears the viewport, `COLOR` sets the drawing colours), also without a console (a web request). In text mode they act on the console.
- `SCREEN 0` returns to text mode. With the console capability it is the text screen; without it, it only ends graphics.
- The IR interpreter's test host provides graphics with an in-memory surface, so `pasic --run` runs the drawing statements and cross-backend golden tests compare `POINT` results. `IMAGE@` is PHP interop there: error 73.

`PRINT`, `LOCATE` and `INKEY$` stay with the console capability and the output stream in graphics modes too: `PRINT` never draws into the image. With a console, the text screen and the image are separate layers; the terminal display (phase 3) shows the text over the image, without drawing it into the image's pixels. Without a console (a web request), `PRINT` writes to the output stream, which is where a web program's HTML goes. Text in the image is drawn with `IPRINT`, or with PHP (`\IMAGESTRING`, `\IMAGETTFTEXT`).

## Implementation

### Runtime library: surfaces

The runtime library stays PHP-independent (DESIGN.md section 20.1). Graphics state and algorithms live in `src/runtime/graphics.cpp`; they draw through a small surface interface that the host implements:

```cpp
struct Surface {
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual std::uint32_t get(int x, int y) const = 0;        // attribute or true colour
    virtual void set(int x, int y, std::uint32_t colour) = 0;  // clipped by the caller
    virtual void fill_span(int x1, int x2, int y, std::uint32_t colour) = 0;  // LINE BF, CLS, PAINT
    virtual void set_palette(int attribute, Rgb rgb) = 0;
    virtual bool true_colour() const = 0;
};
```

`Graphics` (`src/runtime/graphics.cppm`) holds the mode, the pages (surfaces), the palette, foreground and background, viewport, window, graphics cursor, `DRAW` state, and the `IPRINT` text position. The host gives it a factory that makes a palette surface of a size; `SCREEN` calls it once per page. `SCREEN IMAGE` attaches a surface the host made from the program's image. `MemorySurface` is the IR interpreter's.

### Zend host: GD images

PHP's gd extension exports one C function for other extensions: `php_gd_libgdimageptr_from_zval_p()`, which returns the `gdImagePtr` inside a `GdImage`. It exports none that creates a `GdImage` from C. Therefore:

1. **Creating** an image calls PHP's `imagecreate(width, height)` through `zend_call_function` (once per page, on `SCREEN`). The runtime keeps the returned zval.
2. **Drawing** gets the `gdImagePtr` with `php_gd_libgdimageptr_from_zval_p()` at the start of each statement, and writes the image's pixels directly: `pixels[y][x]` for palette images, `tpixels[y][x]` for true-colour ones, and the `red`/`green`/`blue`/`open` palette arrays and `colorsTotal`. The pointer and the pixel arrays are fetched again for every statement and never cached, because PHP functions may replace them (`imagepalettetotruecolor()` frees `pixels` and allocates `tpixels`).
3. **Finding the function** at run time: `DL_FETCH_SYMBOL` on gd's module handle (`zend_module_entry::handle`), or on the PHP binary when gd is built in. pasic does not link against gd or libgd, so it loads without them, and a host without gd simply lacks the capability.

The pasic source (`src/zend/graphics.cpp`) declares the leading fields of libgd's `gdImageStruct` it uses (`pixels`, `sx`, `sy`, `colorsTotal`, `red`, `green`, `blue`, `open`, `transparent`, …, `alpha`, `trueColor`, `tpixels`). The layout has been stable since libgd 2.0, and PHP's bundled libgd and the system libgd share it. A check guards against a different layout, once per process at the first compile (PHP functions cannot be called in MINIT): PHP makes a 3×2 palette image, allocates two colours and sets a pixel, and a 3×2 true-colour image with one pixel set; the mirrored fields must show exactly that. Otherwise the capability is off, and the drawing statements are compile errors.

Statements compile to calls of internal runtime functions, which are always registered (without gd they are never called, because the compiler rejects the statements). `SCREEN`, `COLOR` and `CLS` moved from the CLI-only console functions to the general ones. `IMAGE@` returns the page's zval with its reference count incremented. The arrays of `GET`, `PUT` and `PALETTE USING` pass through two helpers that turn a numeric array's elements into bytes and back (`ArrayBytes`, `ArrayFromBytes`), so the graphics code only sees strings.

**Alternatives considered.**

- *Calling PHP's `imagesetpixel()`/`imagecolorat()` for every pixel.* No layout dependency, but a function call per pixel: `PAINT`, `GET`, `PUT … XOR` and `CIRCLE` are pixel loops, and a full-screen `PAINT` in mode 12 touches 300,000 pixels. Direct access is about two orders of magnitude faster.
- *Using GD's drawing functions* (`gdImageLine`, `gdImageArc`, `gdImageFillToBorder`) by linking libgd. Gives GD's pixels instead of QuickBASIC's, needs libgd headers and the same libgd that PHP's gd uses (bundled or system), and still lacks line styles, XOR and tile painting.
- *A shadow frame buffer copied into a `GdImage` on `IMAGE@`.* Simple, but PHP's drawing would not be visible to BASIC, and every `IMAGE@` would copy the screen.

### Terminal display (phase 3)

In the CLI with an `ansi` console, a graphics mode could be shown in the terminal: the kitty or sixel graphics protocol where the terminal supports it, otherwise Unicode half blocks in true colour. The console's text screen is composited over the visible page at display time, in the mode's cells with the PASIC font, as QuickBASIC showed `PRINT` output on a graphics screen; the image itself keeps only what was drawn. `pasic.graphics` would choose (`auto`, `kitty`, `sixel`, `blocks`, `off`), and a value ending in `.png` would write the visible page at the end of the request, like `pasic.audio=file.wav`, for snapshot runs.

## Phases

1. **Drawing into images** (done, 0.3.0). The graphics capability, `SCREEN` 1, 2, 7, 8, 9, 11, 12, 13, `PSET`, `PRESET`, `LINE`, `CIRCLE`, `PAINT`, `DRAW`, `POINT`, `PMAP`, `VIEW`, `WINDOW`, `PALETTE`, `PALETTE USING`, `COLOR`, `CLS`, `IMAGE@`; the in-memory surface for the IR interpreter; gd in the dev container; the website example's logo.
2. **Images and pages** (done, 0.3.0). `GET`/`PUT` (graphics), `PAINT` tiles, pages (`apage`, `vpage`, `PCOPY`), `SCREEN IMAGE img@`, true-colour images.
3. **Text and display.** The PASIC font and `IPRINT` (done, 0.3.0). Open: the terminal display with the console's text over the image, and PNG snapshots (`pasic.graphics`).

## Tests

- `tests/graphics/` runs with `php -n -d extension=gd -d extension=pasic.so`. The cases draw into small areas and print them as text, one character per pixel, read back with `POINT` (`show.inc.bas`), rather than compare PNG files, whose bytes depend on the libgd and zlib versions.
- `interp_graphics/` runs the same cases in the IR interpreter's in-memory surface, against the same expected files; `image.bas` (PHP's image functions, `SCREEN IMAGE`) is Zend-only.
- `zend/graphics_without_gd` shows the compile errors without gd; `parser/graphics` the statement forms.
- Still to do: comparing the pixels with QuickBASIC 4.5's own (DOSBox screenshots of small reference programs), especially `CIRCLE` with aspects and arcs, `PAINT` borders and `DRAW` angles; a specimen digest of each font size.

## Decided

- The name `IMAGE@`.
- `PRINT` goes to the console or the output stream in every mode; `IPRINT` draws text into the image.
- No mode 10.
- An own font, drawn for PASIC, instead of a third-party one.
- `IMAGE@` without an argument is the active page, the one BASIC draws into.
- `IPRINT` draws the glyphs only; there is no opaque form.
