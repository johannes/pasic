' A small address book in an in-memory SQLite database, through PHP's PDO:
' NEW creates the connection, METHOD calls its methods, FOREACH walks
' result sets, ITEM reads the columns of a row, ARRAY@ builds parameter
' lists, and PDO's class constants come in through CONST. A TYPE is a PHP
' class (pasic\Person), so PDO's fetchObject makes records of it.
'
'   php -d extension=pasic.so examples/addressbook.bas    (needs pdo_sqlite)

DEFINT A-Z

CONST ERRMODE = \PDO::ATTR_ERRMODE
CONST EXCEPTIONS = \PDO::ERRMODE_EXCEPTION
CONST FETCHMODE = \PDO::ATTR_DEFAULT_FETCH_MODE
CONST ASSOC = \PDO::FETCH_ASSOC
CONST KEYPAIR = \PDO::FETCH_KEY_PAIR
CONST BOUND = \PDO::FETCH_BOUND
CONST INTPARAM = \PDO::PARAM_INT

' One row of the table. The fields are named like the columns, so PDO
' fills them; the STRING * 10 fields pad the names to their columns.
TYPE Person
    id AS LONG
    name AS STRING * 10
    city AS STRING * 10
    age AS INTEGER
END TYPE
CONST PERSONCLASS$ = \pasic\Person::class

DECLARE SUB AddPerson (db@, name$, city$, age%)
DECLARE SUB ShowPeople (db@, title$, minAge%)

db@ = NEW@("PDO", "sqlite::memory:")
METHOD db@, "setAttribute", ERRMODE, EXCEPTIONS
METHOD db@, "setAttribute", FETCHMODE, ASSOC
METHOD db@, "exec", "CREATE TABLE people (id INTEGER PRIMARY KEY, name TEXT NOT NULL, city TEXT, age INTEGER)"

' Insert the people from DATA in one transaction, with a prepared statement
METHOD db@, "beginTransaction"
READ count
FOR i = 1 TO count
    READ name$, city$, age
    AddPerson db@, name$, city$, age
NEXT
METHOD db@, "commit"
total@ = METHOD@(db@, "query", "SELECT COUNT(*) FROM people")
PRINT "People:"; METHOD%(total@, "fetchColumn")

ShowPeople db@, "Everybody", 0
ShowPeople db@, "30 and older", 30

' FETCH_KEY_PAIR: the first column becomes the key, the second the value
PRINT
PRINT "City", "People"
byCity@ = METHOD@(db@, "query", "SELECT city, COUNT(*) FROM people GROUP BY city ORDER BY city")
FOREACH city$, n IN METHOD@(byCity@, "fetchAll", KEYPAIR)
    PRINT city$, n
NEXT

' A row as a PHP array (the default fetch mode, FETCH_ASSOC): ITEM reads
' its columns by name
PRINT
oldest@ = METHOD@(METHOD@(db@, "query", "SELECT name, age FROM people ORDER BY age DESC LIMIT 1"), "fetch")
PRINT "Oldest: "; ITEM$(oldest@, "name"); ","; ITEM%(oldest@, "age")

' Columns bound to @ variables: PDO writes them on every fetch
PRINT
q@ = METHOD@(db@, "query", "SELECT name, age FROM people WHERE city = 'Berlin' ORDER BY age DESC")
METHOD q@, "bindColumn", 1, who@
METHOD q@, "bindColumn", 2, years@
DO WHILE METHOD%(q@, "fetch", BOUND)
    who$ = who@
    years = years@
    PRINT who$; " is"; years; "years old"
LOOP

' Updates report the rows they changed
moved@ = METHOD@(db@, "prepare", "UPDATE people SET city = ? WHERE city = ?")
METHOD moved@, "execute", ARRAY@("Leipzig", "Hamburg")
PRINT
PRINT "Moved to Leipzig:"; METHOD%(moved@, "rowCount")

' An SQL error is a PHP exception: under ON ERROR it is ERR 255, with the
' message in ERR$
ON ERROR GOTO DbError
METHOD db@, "exec", "INSERT INTO nowhere VALUES (1)"
PRINT "Continuing after the error"
END

DbError:
    PRINT "Database error"; ERR; "- "; ERR$
    RESUME NEXT

DATA 5
DATA "Ann", "Berlin", 34
DATA "Bob", "Munich", 27
DATA "Cy", "Berlin", 41
DATA "Dee", "Hamburg", 30
DATA "Eve", "Berlin", 19

SUB AddPerson (db@, name$, city$, age%)
    STATIC insert@
    IF \IS_NULL%(insert@) THEN
        insert@ = METHOD@(db@, "prepare", "INSERT INTO people (name, city, age) VALUES (?, ?, ?)")
    END IF
    METHOD insert@, "bindValue", 1, name$
    METHOD insert@, "bindValue", 2, city$
    METHOD insert@, "bindValue", 3, age%, INTPARAM
    METHOD insert@, "execute"
END SUB

SUB ShowPeople (db@, title$, minAge%)
    DIM p AS Person
    PRINT
    PRINT title$
    q@ = METHOD@(db@, "prepare", "SELECT id, name, city, age FROM people WHERE age >= ? ORDER BY name")
    METHOD q@, "bindValue", 1, minAge%, INTPARAM
    METHOD q@, "execute"
    ' fetchObject returns a new pasic\Person per row (false at the end);
    ' assigning it to p copies its fields into the record.
    DO
        row@ = METHOD@(q@, "fetchObject", PERSONCLASS$)
        IF NOT \IS_OBJECT%(row@) THEN EXIT DO
        p = row@
        PRINT USING "##  "; p.id;
        PRINT p.name; p.city; p.age
    LOOP
END SUB
