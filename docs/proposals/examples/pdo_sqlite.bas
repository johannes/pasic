' Example for the FOREACH, METHOD, and NEW proposals: a small address book
' in SQLite through PDO. Not runnable yet: FOREACH, METHOD, and NEW are
' proposals (docs/proposals/). Everything else here exists today.
'
' Run: php -d extension=pasic.so pdo_sqlite.bas   (needs pdo_sqlite)

DEFINT A-Z

CONST ERRMODE% = \PDO::ATTR_ERRMODE
CONST EXCEPTIONS% = \PDO::ERRMODE_EXCEPTION
CONST FETCHMODE% = \PDO::ATTR_DEFAULT_FETCH_MODE
CONST ASSOC% = \PDO::FETCH_ASSOC
CONST INT.PARAM% = \PDO::PARAM_INT

DECLARE SUB AddPerson (db@, name$, city$, age%)
DECLARE SUB ShowPeople (db@, title$, minAge%)

ON ERROR GOTO DbError

db@ = NEW@("PDO", "sqlite::memory:")
METHOD db@, "setAttribute", ERRMODE%, EXCEPTIONS%
METHOD db@, "setAttribute", FETCHMODE%, ASSOC%

METHOD db@, "exec", "CREATE TABLE people (id INTEGER PRIMARY KEY, name TEXT NOT NULL, city TEXT, age INTEGER)"

' Insert a few rows from DATA, in one transaction
METHOD db@, "beginTransaction"
READ count
FOR i = 1 TO count
    READ name$, city$, age
    AddPerson db@, name$, city$, age
NEXT
METHOD db@, "commit"
total@ = METHOD@(db@, "query", "SELECT COUNT(*) FROM people")
PRINT "Inserted"; METHOD%(total@, "fetchColumn")

ShowPeople db@, "Everybody", 0
ShowPeople db@, "30 and older", 30

' Aggregates: one row per city, columns by name
stats@ = METHOD@(db@, "query", "SELECT city, COUNT(*) AS n, AVG(age) AS avg FROM people GROUP BY city ORDER BY city")
PRINT
PRINT "City", "People", "Average age"
FOREACH row@ IN stats@                     ' PDOStatement is Traversable
    FOREACH column$, value$ IN row@        ' each row: column name => value
        SELECT CASE column$
            CASE "city": city$ = value$
            CASE "n": n = VAL(value$)
            CASE "avg": avg# = VAL(value$)
        END SELECT
    NEXT
    PRINT city$, n,
    PRINT USING "##.#"; avg#
NEXT

' An error from SQLite becomes a PASIC error (ERR 255, message in ERR$)
METHOD db@, "exec", "INSERT INTO nowhere VALUES (1)"
PRINT "Continuing after the error"
END

DbError:
    PRINT "Database error"; ERR; ": "; ERR$
    RESUME NEXT

DATA 4
DATA "Ann", "Berlin", 34
DATA "Bob", "Munich", 27
DATA "Cy", "Berlin", 41
DATA "Dee", "Hamburg", 30

SUB AddPerson (db@, name$, city$, age%)
    STATIC insert@
    IF \IS_NULL%(insert@) THEN
        insert@ = METHOD@(db@, "prepare", "INSERT INTO people (name, city, age) VALUES (?, ?, ?)")
    END IF
    METHOD insert@, "bindValue", 1, name$
    METHOD insert@, "bindValue", 2, city$
    METHOD insert@, "bindValue", 3, age%, INT.PARAM%
    METHOD insert@, "execute"
END SUB

SUB ShowPeople (db@, title$, minAge%)
    PRINT
    PRINT title$
    q@ = METHOD@(db@, "prepare", "SELECT id, name, city, age FROM people WHERE age >= ? ORDER BY name")
    METHOD q@, "bindValue", 1, minAge%, INT.PARAM%
    METHOD q@, "execute"
    FOREACH row@ IN q@
        FOREACH column$, value$ IN row@
            PRINT LEFT$(value$ + SPACE$(10), 10);
        NEXT
        PRINT
    NEXT
END SUB
