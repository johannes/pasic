' IMAGE@ and SCREEN IMAGE: BASIC and PHP's image functions on one image
DEFINT A-Z
SCREEN 13
LINE (0, 0)-(9, 9), 4, BF
page@ = IMAGE@
PRINT \IMAGESX%(page@); \IMAGESY%(page@); \IMAGEISTRUECOLOR%(page@)
PRINT \IMAGECOLORAT&(page@, 5, 5)
rgb@ = \IMAGECOLORSFORINDEX@(page@, 4)
PRINT ITEM%(rgb@, "red"); ITEM%(rgb@, "green"); ITEM%(rgb@, "blue")
' PHP draws, BASIC reads
\IMAGESETPIXEL(page@, 20, 20, 14)
PRINT POINT(20, 20)

' A true-colour image made by PHP
img@ = \IMAGECREATETRUECOLOR@(40, 20)
SCREEN IMAGE img@
LINE (0, 0)-(39, 19), &HFF8000, BF
CIRCLE (20, 10), 5, &H0000FF
PRINT HEX$(\IMAGECOLORAT&(img@, 1, 1)); " "; HEX$(\IMAGECOLORAT&(img@, 25, 10)); " "; HEX$(POINT(2, 2))
COLOR &HFFFFFF
IPRINT (0, 0), "A"
PRINT HEX$(\IMAGECOLORAT&(img@, 3, 2))
same@ = IMAGE@
PRINT \SPL_OBJECT_ID&(same@) = \SPL_OBJECT_ID&(img@)
\OB_START
\IMAGEPNG(img@)
png$ = \OB_GET_CLEAN$()
PRINT LEFT$(png$, 4) = CHR$(137) + "PNG"

' A palette image: attributes are its colour indexes
pal@ = \IMAGECREATE@(8, 8)
black = \IMAGECOLORALLOCATE%(pal@, 0, 0, 0)
red = \IMAGECOLORALLOCATE%(pal@, 255, 0, 0)
SCREEN IMAGE pal@
PSET (3, 3), red
PRINT \IMAGECOLORAT&(pal@, 3, 3); POINT(3, 3)
PALETTE 1, &H00FF00
rgb@ = \IMAGECOLORSFORINDEX@(pal@, 1)
PRINT ITEM%(rgb@, "red"); ITEM%(rgb@, "green")
ON ERROR GOTO Failed
SCREEN IMAGE rgb@
PRINT "done"
END
Failed:
PRINT "error"; ERR
RESUME NEXT
