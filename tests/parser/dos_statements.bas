' DOS file system and compatibility statements
NAME "a.txt" AS "b.txt"
MKDIR "d": CHDIR "d": CHDIR "..": RMDIR "d"
FILES
FILES "*.BAS"
RESET
ENVIRON "PATH=/bin"
SLEEP 1
LOCK #1
LOCK 1, 5
UNLOCK #1, 2 TO 7
UNLOCK #1, TO 7
WIDTH #2, 40
WIDTH 80
TRON: TROFF
CLEAR
CLEAR , , 2048
OPEN "f" FOR RANDOM ACCESS READ WRITE SHARED AS #1 LEN = 64
OPEN "f" FOR BINARY ACCESS READ LOCK WRITE AS #2
OPEN "f" FOR INPUT LOCK READ WRITE AS #3
' Soft keywords: still names where an assignment follows
name = 1
files(2) = 3
lock.x = 4
