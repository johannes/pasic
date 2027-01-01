# Graphics

PASIC draws QuickBASIC's graphics into images of PHP's [GD extension](https://www.php.net/manual/en/book.image.php). `SCREEN 12` makes a 640×480 image, and `LINE`, `CIRCLE`, `PAINT` and the other drawing statements set its pixels as QuickBASIC sets them on a VGA card. The image is an ordinary PHP `GdImage`: a program gets it with `IMAGE@` and hands it to PHP's image functions, for example to send it to the browser as a PNG.

```basic
SCREEN 12                                 ' 640×480, 16 colours
LINE (0, 0)-(639, 479), 1, BF             ' blue background
CIRCLE (320, 240), 100, 14                ' yellow circle
PAINT (320, 240), 4, 14                   ' red inside, up to the yellow border
COLOR 15
IPRINT (296, 232), "PASIC"                ' text in the image

\HEADER("Content-Type: image/png")
\IMAGEPNG(IMAGE@)
```

Graphics need PHP's gd extension (`php -m` lists `gd`). They work wherever gd is loaded: in the PHP command line and on a web server alike, since drawing into an image needs no screen. Without gd, the drawing statements are compile errors:

```text
PSET needs the graphics capability (the PHP gd extension)
```

## Screen modes

| Mode | Size | Colours | Text cell | Pages |
|---|---|---|---|---|
| 1 | 320×200 | 4 (CGA palettes) | 8×8 | 1 |
| 2 | 640×200 | 2 | 8×8 | 1 |
| 7 | 320×200 | 16 | 8×8 | 8 |
| 8 | 640×200 | 16 | 8×8 | 4 |
| 9 | 640×350 | 16 of 64 | 8×14 | 2 |
| 11 | 640×480 | 2 | 8×16 | 1 |
| 12 | 640×480 | 16 | 8×16 | 1 |
| 13 | 320×200 | 256 | 8×8 | 1 |

Each page is a GD palette image of the mode's size, with the mode's default palette, so a colour attribute is a palette index. `SCREEN mode, , apage, vpage` selects the pages, and `SCREEN 0` ends graphics. Mode 10 and the Hercules and Olivetti modes 3 and 4 raise error 5 (`Illegal function call`).

## Statements and functions

These work as in QuickBASIC 4.5:

| Statement or function | |
|---|---|
| `PSET [STEP](x, y) [, colour]`, `PRESET …` | One pixel |
| `LINE [[STEP](x1, y1)]-[STEP](x2, y2) [, [colour] [, [B \| BF] [, style%]]]` | Lines, boxes, filled boxes, line styles |
| `CIRCLE [STEP](x, y), radius [, [colour] [, [start] [, [end] [, aspect]]]]` | Circles, ellipses, arcs, and pie slices (negative angles) |
| `PAINT [STEP](x, y) [, [colour \| tile$] [, border]]` | Fills up to a border colour, with a colour or a tile pattern |
| `DRAW commands$` | `U D L R E F G H M B N A TA C P S` |
| `POINT(x, y)`, `POINT(n)` | The colour of a pixel (-1 outside the viewport); the graphics cursor |
| `PMAP(coordinate, n)` | Converts between `WINDOW` and pixel coordinates |
| `VIEW [[SCREEN] (x1, y1)-(x2, y2) [, [fill] [, border]]]` | The viewport; drawing is clipped to it |
| `WINDOW [[SCREEN] (x1, y1)-(x2, y2)]` | Your own coordinates |
| `PALETTE [attribute, colour]`, `PALETTE USING array(index)` | Changes the palette; every pixel of that attribute changes colour |
| `COLOR` | The drawing colours, as in QuickBASIC for each mode |
| `CLS` | Clears the viewport |
| `GET (x1, y1)-(x2, y2), array(index)`, `PUT (x, y), array(index) [, verb]` | Copies a rectangle into a numeric array and back, in QuickBASIC's layout, so the usual array-size formulas apply |
| `PCOPY source, destination` | Copies a page |

Differences from QuickBASIC:

- **The image is not shown.** PASIC has no graphics display; the program decides what happens with the image (send it, save it, process it). In the PHP command line, the [console](console.md) keeps showing text only.
- **`PRINT` does not draw.** `PRINT`, `LOCATE` and `INPUT` keep writing to the console or to the output stream, which on a web server is the page. Text in the image is drawn with `IPRINT` (below). In a graphics mode, `COLOR` and `CLS` act on the image and leave the console alone.
- `DRAW`'s `X` command and `=` work with `VARPTR$`: `DRAW "X" + VARPTR$(shape$)` draws another string, and `DRAW "R=" + VARPTR$(n%)` takes a number from a variable. `VARPTR$` passes the variable's current value instead of its address, which gives the same result. Its result is only meant for `DRAW` and `PLAY`; anywhere else in a `DRAW` or `PLAY` string it is error 5.
- `PAINT`'s third argument, `background$`, is accepted and ignored: the fill always stops at the border colour.

## IMAGE@

`IMAGE@` returns the image the program draws into, as an [`@` value](../extensions/opaque-values.md); `IMAGE@(page)` returns another page's. It is the same `GdImage` object, not a copy: whatever PHP draws into it, BASIC sees, and the other way round.

```basic
img@ = IMAGE@
\IMAGESTRING(img@, 5, 10, 10, "Drawn by PHP", 15)
PRINT POINT(12, 14)                       ' BASIC sees PHP's pixels
\IMAGEPNG(img@, "picture.png")
small@ = \IMAGESCALE@(img@, 160)          ' a new image; BASIC keeps drawing into img@
```

## SCREEN IMAGE

`SCREEN IMAGE img@` draws into an image that PHP made, of any size. It replaces the screen mode until the next `SCREEN`.

```basic
chart@ = \IMAGECREATETRUECOLOR@(400, 120)
SCREEN IMAGE chart@
LINE (0, 0)-(399, 119), &HFFFFFF, BF      ' colours are &HRRGGBB
FOR i = 0 TO 9
    LINE (i * 40 + 5, 119)-STEP(30, -values(i)), &H2457A6, BF
NEXT
```

- On a **true-colour** image, a colour is GD's colour value, `&HRRGGBB`, with transparency in the top bits (`&H7F000000` is fully transparent), as `imagecolorallocatealpha()` returns it. `POINT` returns such values. `PALETTE` raises error 5.
- On a **palette** image, a colour is a palette index, as in the screen modes, and `PALETTE index, &HRRGGBB` sets an entry.
- Circles are round: the pixels are taken to be square.
- The image stays PHP's: another `SCREEN` stops drawing into it, but does not destroy it.

## IPRINT

`IPRINT` draws text into the image. It takes what `PRINT` takes and formats it the same way (spaces around numbers, `;` and `,`, `USING`, `TAB`, `SPC`), then draws the characters in the current colour:

```basic
SCREEN 12
COLOR 14
IPRINT (8, 8), "Score:"; score%           ' at pixel (8, 8): the top left of the first character
IPRINT "Level"; level%                    ' the next line, at the same x
IPRINT STEP(16, 0), USING "##.#"; t#      ' 16 pixels right of where the last IPRINT ended
```

- **Position.** `(x, y)` is the top-left corner of the first character, in the coordinates of `PSET`, so `WINDOW` and `VIEW` apply. `STEP(dx, dy)` is relative to where the text would continue. Without a position, `IPRINT` continues after the last one: on the same line after a trailing `;` or `,`, otherwise on the next line, at the x where the line started. `SCREEN` and `CLS` move the position to the top left.
- **Pixels.** Only the characters' pixels are drawn; the background shows through. Text is clipped to the viewport and does not wrap.
- **Font.** PASIC's own font, with the 256 characters of code page 437, as on the DOS screen: box drawing, blocks, `CHR$(219)`, accented letters. The character cell is the mode's (see the table); on a `SCREEN IMAGE` image it is 8×16.

## An image for a web page

The [address book website](../examples/website.md) draws its logo on each request:

```basic
img@ = \IMAGECREATETRUECOLOR@(150, 40)
SCREEN IMAGE img@
LINE (1, 1)-(148, 37), &H2457A6, BF
CIRCLE (21, 13), 4, &H5B6B82
PAINT (21, 13), &H5B6B82, &H5B6B82
COLOR &HFFD84A
IPRINT (42, 2), "PASIC"
big@ = \IMAGESCALE@(img@, 300, 80, \IMG_NEAREST_NEIGHBOUR)
\HEADER("Content-Type: image/png")
\IMAGEPNG(big@)
```

## The pasic interpreter

`pasic --run` draws into memory: the drawing statements, `POINT` and `IPRINT` work, so programs that compute with their pixels run there too. `IMAGE@` and `SCREEN IMAGE` need PHP and raise error 73 (`Advanced feature unavailable`).
