' Address book website: a PASIC program as a web application.
'
' Lists people, shows one address, and adds new ones. The addresses are in an
' SQLite database in memory. A persistent PDO connection keeps the database
' alive between requests for as long as the server runs; restarting the
' server starts again with the sample data.
'
'   examples/website/serve        in the container: http://localhost:8080/
'   php -d extension=build/src/pasic.so -S localhost:8080 examples/website/app.bas
'
' This file is the built-in server's router script: it runs for every
' request, and serves the stylesheet as well as the pages.
'
' Pages:  /                       the list
'         ?action=show&id=n       one address
'         ?action=add             the form; it posts back to the same URL

DEFINT A-Z

CONST ERRMODE = \PDO::ATTR_ERRMODE
CONST EXCEPTIONS = \PDO::ERRMODE_EXCEPTION
CONST PERSISTENT = \PDO::ATTR_PERSISTENT
CONST ASSOC = \PDO::FETCH_ASSOC
CONST BOUND = \PDO::FETCH_BOUND
CONST VALIDEMAIL = \FILTER_VALIDATE_EMAIL
CONST PHPVERSION$ = \PHP_VERSION
CONST URLPATH = \PHP_URL_PATH
CONST FIELDS = 7
CONST SEEOTHER = 303
CONST NOTFOUND = 404

DECLARE FUNCTION OpenDatabase@ ()
DECLARE FUNCTION InsertPerson (db@, v$())
DECLARE FUNCTION FieldIndex (column$)
DECLARE FUNCTION H$ (text$)
DECLARE FUNCTION N$ (number)
DECLARE SUB ListPeople (db@)
DECLARE SUB ShowPerson (db@, id)
DECLARE SUB AddForm (v$(), message$)
DECLARE SUB SaveAddress (db@)
DECLARE SUB PageStart (title$)
DECLARE SUB PageEnd ()

' The columns of the table and their labels on the pages
DIM SHARED column$(1 TO FIELDS), label$(1 TO FIELDS)
RESTORE Columns
FOR i = 1 TO FIELDS
    READ column$(i), label$(i)
NEXT

' The stylesheet next to this file; other paths are pages
IF \PARSE_URL$(SERVER$("REQUEST_URI"), URLPATH) = "/style.css" THEN
    \HEADER("Content-Type: text/css")
    \READFILE(\DIRNAME$(SERVER$("SCRIPT_FILENAME")) + "/style.css")
    END
END IF

db@ = OpenDatabase@

SELECT CASE GET$("action")
CASE "show"
    ShowPerson db@, VAL(GET$("id"))
CASE "add"
    IF SERVER$("REQUEST_METHOD") = "POST" THEN
        SaveAddress db@
    ELSE
        DIM empty$(1 TO FIELDS)
        AddForm empty$(), ""
    END IF
CASE ELSE
    ListPeople db@
END SELECT
END

Columns:
DATA name, Name, street, Street, zip, Postcode, city, City
DATA country, Country, email, E-mail, phone, Phone

' Sample data: the number of people, then one line each, in column order
People:
DATA 5
DATA "Anna Berger", "Lindenallee 12", "10115", "Berlin", "Germany", "anna@example.org", "+49 30 555 0101"
DATA "Ben Okafor", "14 Harbour Lane", "BS1 4RT", "Bristol", "United Kingdom", "ben@example.com", ""
DATA "Clara Jensen", "Nørregade 7", "1165", "Copenhagen", "Denmark", "", "+45 33 55 01 02"
DATA "David Moreau", "3 rue des Lilas", "69003", "Lyon", "France", "david@example.net", ""
DATA "Emma Rossi", "Via Roma 21", "40121", "Bologna", "Italy", "emma@example.org", "+39 051 555 0199"

' Connects to the database, creating and filling it on the first request.
FUNCTION OpenDatabase@ ()
    ' The options array [PDO::ATTR_PERSISTENT => -1]: PHP keeps the
    ' connection, and with it the in-memory database, after the request.
    ' user@ and password@ are never assigned, so they are null.
    options@ = \ARRAY_FILL@(PERSISTENT, 1, -1)
    db@ = NEW@("PDO", "sqlite::memory:", user@, password@, options@)
    METHOD db@, "setAttribute", ERRMODE, EXCEPTIONS
    METHOD db@, "exec", "CREATE TABLE IF NOT EXISTS people (id INTEGER PRIMARY KEY, name TEXT NOT NULL, street TEXT, zip TEXT, city TEXT, country TEXT, email TEXT, phone TEXT)"
    IF METHOD%(METHOD@(db@, "query", "SELECT COUNT(*) FROM people"), "fetchColumn") = 0 THEN
        DIM v$(1 TO FIELDS)
        RESTORE People
        READ count
        FOR p = 1 TO count
            FOR i = 1 TO FIELDS
                READ v$(i)
            NEXT
            id = InsertPerson(db@, v$())
        NEXT
    END IF
    OpenDatabase@ = db@
END FUNCTION

' Inserts one person (the values in column order) and returns the new id.
FUNCTION InsertPerson (db@, v$())
    insert@ = METHOD@(db@, "prepare", "INSERT INTO people (name, street, zip, city, country, email, phone) VALUES (?, ?, ?, ?, ?, ?, ?)")
    FOR i = 1 TO FIELDS
        METHOD insert@, "bindValue", i, v$(i)
    NEXT
    METHOD insert@, "execute"
    InsertPerson = METHOD%(db@, "lastInsertId")
END FUNCTION

' The list of people. PDO writes the columns into the bound @ variables on
' every fetch.
SUB ListPeople (db@)
    PageStart "Address book"
    q@ = METHOD@(db@, "query", "SELECT id, name, city, country FROM people ORDER BY name COLLATE NOCASE")
    METHOD q@, "bindColumn", 1, id@
    METHOD q@, "bindColumn", 2, name@
    METHOD q@, "bindColumn", 3, city@
    METHOD q@, "bindColumn", 4, country@
    PRINT "<table>"
    PRINT "<tr><th>Name</th><th>City</th><th>Country</th></tr>"
    DO WHILE METHOD%(q@, "fetch", BOUND)
        id = id@
        name$ = name@: city$ = city@: country$ = country@
        PRINT "<tr><td><a href='/?action=show&amp;id="; N$(id); "'>"; H$(name$); "</a></td>";
        PRINT "<td>"; H$(city$); "</td><td>"; H$(country$); "</td></tr>"
        people = people + 1
    LOOP
    PRINT "</table>"
    PRINT "<p>"; N$(people); " people. <a class='button' href='/?action=add'>Add an address</a></p>"
    PageEnd
END SUB

' One address. The row comes back as a PHP array (column => value), which
' FOREACH walks.
SUB ShowPerson (db@, id)
    q@ = METHOD@(db@, "prepare", "SELECT * FROM people WHERE id = ?")
    METHOD q@, "bindValue", 1, id
    METHOD q@, "execute"
    row@ = METHOD@(q@, "fetch", ASSOC)
    IF NOT \IS_ARRAY%(row@) THEN
        \HTTP_RESPONSE_CODE(NOTFOUND)
        PageStart "Not found"
        PRINT "<p>There is no address number "; N$(id); ".</p>"
        PRINT "<p><a href='/'>Back to the list</a></p>"
        PageEnd
        EXIT SUB
    END IF

    DIM v$(1 TO FIELDS)
    FOREACH c$, value$ IN row@
        i = FieldIndex(c$)
        IF i THEN v$(i) = value$
    NEXT

    PageStart v$(1)
    PRINT "<dl>"
    FOR i = 2 TO FIELDS
        IF v$(i) <> "" THEN
            PRINT "<dt>"; label$(i); "</dt><dd>";
            IF column$(i) = "email" THEN
                PRINT "<a href='mailto:"; H$(v$(i)); "'>"; H$(v$(i)); "</a>";
            ELSE
                PRINT H$(v$(i));
            END IF
            PRINT "</dd>"
        END IF
    NEXT
    PRINT "</dl>"
    PRINT "<p><a href='/'>Back to the list</a></p>"
    PageEnd
END SUB

' The form for a new address, filled with v$() and with an error message
' when the last attempt was not valid.
SUB AddForm (v$(), message$)
    PageStart "Add an address"
    IF message$ <> "" THEN PRINT "<p class='error'>"; H$(message$); "</p>"
    PRINT "<form method='post' action='/?action=add'>"
    FOR i = 1 TO FIELDS
        SELECT CASE column$(i)
        CASE "email": kind$ = "email"
        CASE "phone": kind$ = "tel"
        CASE ELSE: kind$ = "text"
        END SELECT
        PRINT "<label>"; label$(i); " <input type='"; kind$; "' name='"; column$(i); "' value='"; H$(v$(i)); "'";
        IF i = 1 THEN PRINT " required autofocus";
        PRINT "></label>"
    NEXT
    PRINT "<p><button>Save</button> <a href='/'>Cancel</a></p>"
    PRINT "</form>"
    PageEnd
END SUB

' Handles the posted form: shows it again with a message, or saves the
' address and redirects to its page (POST, redirect, GET).
SUB SaveAddress (db@)
    DIM v$(1 TO FIELDS)
    FOR i = 1 TO FIELDS
        v$(i) = \TRIM$(POST$(column$(i)))
    NEXT
    IF v$(1) = "" THEN
        AddForm v$(), "Please enter a name."
    ELSEIF v$(6) <> "" AND NOT \IS_STRING%(\FILTER_VAR@(v$(6), VALIDEMAIL)) THEN
        AddForm v$(), "That e-mail address does not look right."
    ELSE
        id = InsertPerson(db@, v$())
        \HEADER("Location: /?action=show&id=" + N$(id), -1, SEEOTHER)
    END IF
END SUB

FUNCTION FieldIndex (c$)
    FOR i = 1 TO FIELDS
        IF column$(i) = c$ THEN FieldIndex = i: EXIT FUNCTION
    NEXT
END FUNCTION

SUB PageStart (title$)
    PRINT "<!DOCTYPE html>"
    PRINT "<html lang='en'><head><meta charset='utf-8'>"
    PRINT "<meta name='viewport' content='width=device-width, initial-scale=1'>"
    PRINT "<title>"; H$(title$); "</title><link rel='stylesheet' href='/style.css'></head><body>"
    PRINT "<header><h1><a href='/'>"; H$(title$); "</a></h1></header>"
END SUB

SUB PageEnd ()
    PRINT "<footer>Written in PASIC, served by PHP "; PHPVERSION$; "</footer>"
    PRINT "</body></html>"
END SUB

' Text for HTML: <, >, &, and quotes escaped
FUNCTION H$ (text$)
    H$ = \HTMLSPECIALCHARS$(text$)
END FUNCTION

' A number without PRINT's leading space
FUNCTION N$ (number)
    N$ = LTRIM$(STR$(number))
END FUNCTION
