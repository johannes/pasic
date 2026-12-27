' PLAY, SOUND, and PLAY(n) (console capability). Without a terminal the
' music takes no time and, with pasic.audio=auto, makes no sound.
ON ERROR GOTO Trap
PLAY "T160 O1 L8 CDEDCD L4 ECC"
PLAY "MB O0 L16 >CCCE"
PRINT "queued:"; PLAY(0)
SOUND 440, 2
SOUND 32767, 1
PLAY "Q"
SOUND 20, 1
PRINT "done"
END
Trap:
PRINT "error"; ERR; "at line"; ERL
RESUME NEXT
