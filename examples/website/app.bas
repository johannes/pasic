<?php http_response_code(500); exit("This program requires PASIC.\n"); __halt_compiler(); ?>
' Address book website: a PASIC program as a web application.
'
' Lists people, shows one address, and adds new ones. The addresses are in
' the SQLite database file addresses.db next to this file, which the first
' request creates with sample data. Delete the file to start again.
'
'   examples/website/serve        in the container: http://localhost:8080/
'   php -d extension=build/src/pasic.so -S localhost:8080 examples/website/app.bas
'
' This file is the built-in server's router script: it runs for every
' request, and serves the stylesheet as well as the pages.
'
' The first line is a guard for PHP without PASIC: there, a .bas file would
' be sent as text, source code and all. PHP runs the line instead, answers
' 500 with a short message, and stops reading the file. PASIC skips it.
'
' Pages:  GET  /                  the list
'         GET  /address/anna-berger   one address, by the person's name
'         GET  /new               the form for a new address
'         POST /address           saves it and redirects to its page
'         GET  /logo.png          the logo, drawn with BASIC's graphics
'                                 statements on each request (needs PHP's
'                                 gd extension)
'
' Each address's URL comes from the name: lower case, ASCII (with PHP's intl
' extension), and a number added when two people have the same name.
'
' A row of the table is a Person record. A TYPE is a PHP class
' (pasic\Person), so PDO's fetchObject creates the record from the row.

DEFINT A-Z

CONST ERRMODE = \PDO::ATTR_ERRMODE
CONST EXCEPTIONS = \PDO::ERRMODE_EXCEPTION
CONST BOUND = \PDO::FETCH_BOUND
CONST VALIDEMAIL = \FILTER_VALIDATE_EMAIL
CONST PHPVERSION$ = \PHP_VERSION
CONST URLPATH = \PHP_URL_PATH
CONST FIELDS = 7
CONST SEEOTHER = 303
CONST NOTFOUND = 404
CONST NOTALLOWED = 405
CONST UNPROCESSABLE = 422

' One row of the people table: the fields have the names of the columns.
' Fixed-length strings, as QuickBASIC records have them: longer values are
' cut, shorter ones padded with spaces (RTRIM$ removes them).
TYPE Person
    id AS LONG
    slug AS STRING * 80
    name AS STRING * 60
    street AS STRING * 60
    zip AS STRING * 12
    city AS STRING * 40
    country AS STRING * 40
    email AS STRING * 80
    phone AS STRING * 30
END TYPE
CONST PERSONCLASS$ = \pasic\Person::class

DECLARE FUNCTION OpenDatabase@ ()
DECLARE FUNCTION InsertPerson$ (db@, v$())
DECLARE FUNCTION UrlName$ (text$)
DECLARE FUNCTION H$ (text$)
DECLARE FUNCTION N$ (number)
DECLARE SUB ListPeople (db@)
DECLARE SUB ShowPerson (db@, slug$)
DECLARE SUB Detail (i, value$)
DECLARE SUB AddForm (v$(), message$)
DECLARE SUB SaveAddress (db@)
DECLARE SUB NotFound (message$)
DECLARE SUB PageStart (title$)
DECLARE SUB PageEnd ()
DECLARE SUB Logo ()

' The columns of the table, their labels on the pages, and their lengths
' in the Person record
DIM SHARED column$(1 TO FIELDS), label$(1 TO FIELDS), maxlen(1 TO FIELDS)
RESTORE Columns
FOR i = 1 TO FIELDS
    READ column$(i), label$(i), maxlen(i)
NEXT

' The path of the URL, without the query string, picks the page
path$ = \PARSE_URL$(SERVER$("REQUEST_URI"), URLPATH)
method$ = SERVER$("REQUEST_METHOD")

' The stylesheet next to this file
IF path$ = "/style.css" THEN
    \HEADER("Content-Type: text/css")
    \READFILE(\DIRNAME$(SERVER$("SCRIPT_FILENAME")) + "/style.css")
    END
END IF

' The logo in the page header
IF path$ = "/logo.png" THEN
    Logo
    END
END IF

db@ = OpenDatabase@

IF path$ = "/" THEN
    ListPeople db@
ELSEIF path$ = "/new" THEN
    DIM empty$(1 TO FIELDS)
    AddForm empty$(), ""
ELSEIF path$ = "/address" THEN
    IF method$ = "POST" THEN
        SaveAddress db@
    ELSE
        \HTTP_RESPONSE_CODE(NOTALLOWED)
        \HEADER("Allow: POST")
        PageStart "Method not allowed"
        PRINT "<p>New addresses are posted here by the <a href='/new'>form</a>.</p>"
        PageEnd
    END IF
ELSEIF LEFT$(path$, 9) = "/address/" THEN
    ShowPerson db@, MID$(path$, 10)
ELSE
    NotFound "There is no page at this address."
END IF
END

Columns:
DATA name, Name, 60, street, Street, 60, zip, Postcode, 12, city, City, 40
DATA country, Country, 40, email, E-mail, 80, phone, Phone, 30

' Sample data: the number of people, then one line each, in column order
People:
DATA 5
DATA "Anna Berger", "Lindenallee 12", "10115", "Berlin", "Germany", "anna@example.org", "+49 30 555 0101"
DATA "Ben Okafor", "14 Harbour Lane", "BS1 4RT", "Bristol", "United Kingdom", "ben@example.com", ""
DATA "Clara Jensen", "Nørregade 7", "1165", "Copenhagen", "Denmark", "", "+45 33 55 01 02"
DATA "David Moreau", "3 rue des Lilas", "69003", "Lyon", "France", "david@example.net", ""
DATA "Emma Rossi", "Via Roma 21", "40121", "Bologna", "Italy", "emma@example.org", "+39 051 555 0199"

' Connects to the database file next to this program; SQLite creates it on
' the first request, and the table is filled with the sample people.
FUNCTION OpenDatabase@ ()
    file$ = \DIRNAME$(SERVER$("SCRIPT_FILENAME")) + "/addresses.db"
    db@ = NEW@("PDO", "sqlite:" + file$)
    METHOD db@, "setAttribute", ERRMODE, EXCEPTIONS
    METHOD db@, "exec", "CREATE TABLE IF NOT EXISTS people (id INTEGER PRIMARY KEY, slug TEXT NOT NULL UNIQUE, name TEXT NOT NULL, street TEXT, zip TEXT, city TEXT, country TEXT, email TEXT, phone TEXT)"
    IF METHOD%(METHOD@(db@, "query", "SELECT COUNT(*) FROM people"), "fetchColumn") = 0 THEN
        DIM v$(1 TO FIELDS)
        RESTORE People
        READ count
        FOR p = 1 TO count
            FOR i = 1 TO FIELDS
                READ v$(i)
            NEXT
            slug$ = InsertPerson$(db@, v$())
        NEXT
    END IF
    OpenDatabase@ = db@
END FUNCTION

' Inserts one person (the values in column order) and returns the slug of
' the new address's URL: the name's slug, or with -2, -3, ... added when
' another person has it already.
FUNCTION InsertPerson$ (db@, v$())
    base$ = UrlName$(v$(1))
    taken@ = METHOD@(db@, "prepare", "SELECT COUNT(*) FROM people WHERE slug = ?")
    slug$ = base$
    copy = 1
    DO
        METHOD taken@, "execute", ARRAY@(slug$)
        IF METHOD%(taken@, "fetchColumn") = 0 THEN EXIT DO
        copy = copy + 1
        slug$ = base$ + "-" + N$(copy)
    LOOP

    ' The parameters: the slug, then v$(1) to v$(7). TOARRAY@ makes a PHP
    ' array of v$() with the subscripts as keys; array_merge numbers the
    ' elements of both arrays from 0.
    insert@ = METHOD@(db@, "prepare", "INSERT INTO people (slug, name, street, zip, city, country, email, phone) VALUES (?, ?, ?, ?, ?, ?, ?, ?)")
    METHOD insert@, "execute", \ARRAY_MERGE@(ARRAY@(slug$), TOARRAY@(v$()))
    InsertPerson$ = slug$
END FUNCTION

' "Clara Jensen" becomes "clara-jensen", "Søren Ørsted" "soren-orsted": ICU
' turns the text into lower-case ASCII, and every run of other characters
' becomes one "-".
FUNCTION UrlName$ (text$)
    s$ = \TRANSLITERATOR_TRANSLITERATE$("Any-Latin; Latin-ASCII; Lower()", text$)
    s$ = \TRIM$(\PREG_REPLACE$("/[^a-z0-9]+/", "-", s$), "-")
    IF s$ = "" THEN s$ = "person"
    UrlName$ = s$
END FUNCTION

' The list of people. PDO writes the columns into the bound @ variables on
' every fetch; passed to H$, they convert to strings like an assignment.
SUB ListPeople (db@)
    PageStart "Address book"
    q@ = METHOD@(db@, "query", "SELECT slug, name, city, country FROM people ORDER BY name COLLATE NOCASE")
    METHOD q@, "bindColumn", 1, slug@
    METHOD q@, "bindColumn", 2, name@
    METHOD q@, "bindColumn", 3, city@
    METHOD q@, "bindColumn", 4, country@
    PRINT "<table>"
    PRINT "<tr><th>Name</th><th>City</th><th>Country</th></tr>"
    DO WHILE METHOD%(q@, "fetch", BOUND)
        PRINT "<tr><td><a href='/address/"; H$(slug@); "'>"; H$(name@); "</a></td>";
        PRINT "<td>"; H$(city@); "</td><td>"; H$(country@); "</td></tr>"
        people = people + 1
    LOOP
    PRINT "</table>"
    PRINT "<p>"; N$(people); " people. <a class='button' href='/new'>Add an address</a></p>"
    PageEnd
END SUB

' One address. PDO's fetchObject makes a pasic\Person object of the row
' (false if there is none), and assigning it to p copies its fields.
SUB ShowPerson (db@, slug$)
    DIM p AS Person
    q@ = METHOD@(db@, "prepare", "SELECT * FROM people WHERE slug = ?")
    METHOD q@, "execute", ARRAY@(slug$)
    row@ = METHOD@(q@, "fetchObject", PERSONCLASS$)
    IF NOT \IS_OBJECT%(row@) THEN
        NotFound "There is no such address."
        EXIT SUB
    END IF
    p = row@

    PageStart RTRIM$(p.name)
    PRINT "<dl>"
    Detail 2, p.street
    Detail 3, p.zip
    Detail 4, p.city
    Detail 5, p.country
    email$ = RTRIM$(p.email)
    IF email$ <> "" THEN
        PRINT "<dt>"; label$(6); "</dt><dd><a href='mailto:"; H$(email$); "'>"; H$(email$); "</a></dd>"
    END IF
    Detail 7, p.phone
    PRINT "</dl>"
    PRINT "<p><a href='/'>Back to the list</a></p>"
    PageEnd
END SUB

' One line of an address, with the label of column i, if it has a value.
SUB Detail (i, value$)
    v$ = RTRIM$(value$)
    IF v$ <> "" THEN PRINT "<dt>"; label$(i); "</dt><dd>"; H$(v$); "</dd>"
END SUB

' The form for a new address, filled with v$() and with an error message
' when the last attempt was not valid.
SUB AddForm (v$(), message$)
    PageStart "Add an address"
    IF message$ <> "" THEN PRINT "<p class='error'>"; H$(message$); "</p>"
    PRINT "<form method='post' action='/address'>"
    FOR i = 1 TO FIELDS
        SELECT CASE column$(i)
        CASE "email": kind$ = "email"
        CASE "phone": kind$ = "tel"
        CASE ELSE: kind$ = "text"
        END SELECT
        PRINT "<label>"; label$(i); " <input type='"; kind$; "' name='"; column$(i); "' value='"; H$(v$(i)); "'";
        PRINT " maxlength='"; N$(maxlen(i)); "'";
        IF i = 1 THEN PRINT " required autofocus";
        PRINT "></label>"
    NEXT
    PRINT "<p><button>Save</button> <a href='/'>Cancel</a></p>"
    PRINT "</form>"
    PageEnd
END SUB

' Handles the posted form: shows it again with a message (status 422), or
' saves the address and redirects to its page (POST, redirect, GET).
SUB SaveAddress (db@)
    DIM v$(1 TO FIELDS)
    FOR i = 1 TO FIELDS
        v$(i) = \TRIM$(POST$(column$(i)))
    NEXT
    ' The fields of a Person record have fixed lengths (in bytes).
    long = 0
    FOR i = 1 TO FIELDS
        IF LEN(v$(i)) > maxlen(i) THEN long = i
    NEXT
    IF v$(1) = "" THEN
        \HTTP_RESPONSE_CODE(UNPROCESSABLE)
        AddForm v$(), "Please enter a name."
    ELSEIF long THEN
        \HTTP_RESPONSE_CODE(UNPROCESSABLE)
        AddForm v$(), label$(long) + " is too long."
    ELSEIF v$(6) <> "" AND NOT \IS_STRING%(\FILTER_VAR@(v$(6), VALIDEMAIL)) THEN
        \HTTP_RESPONSE_CODE(UNPROCESSABLE)
        AddForm v$(), "That e-mail address does not look right."
    ELSE
        slug$ = InsertPerson$(db@, v$())
        \HEADER("Location: /address/" + slug$, -1, SEEOTHER)
    END IF
END SUB

' A 404 page; the status code is set before the first PRINT
SUB NotFound (message$)
    \HTTP_RESPONSE_CODE(NOTFOUND)
    PageStart "Not found"
    PRINT "<p>"; H$(message$); "</p>"
    PRINT "<p><a href='/'>Back to the list</a></p>"
    PageEnd
END SUB

SUB PageStart (title$)
    PRINT "<!DOCTYPE html>"
    PRINT "<html lang='en'><head><meta charset='utf-8'>"
    PRINT "<meta name='viewport' content='width=device-width, initial-scale=1'>"
    PRINT "<title>"; H$(title$); "</title><link rel='stylesheet' href='/style.css'></head><body>"
    PRINT "<header><a href='/'><img src='/logo.png' alt='PASIC Address book' width='300' height='80'></a>"
    PRINT "<h1>"; H$(title$); "</h1></header>"
END SUB

' The logo: drawn into a GD image with LINE, CIRCLE, PAINT and IPRINT,
' doubled in size with PHP's imagescale(), and sent as a PNG.
SUB Logo
    CONST W = 150, HEIGHT = 40
    CONST BLUE& = &H2457A6, DARK& = &H173B73, PAPER& = &HF4F1E8, INK& = &H5B6B82
    CONST GOLD& = &HFFD84A, WHITE& = &HFFFFFF, CLEAR& = &H7F000000
    CONST NEAREST = \IMG_NEAREST_NEIGHBOUR
    img@ = \IMAGECREATETRUECOLOR@(W, HEIGHT)
    SCREEN IMAGE img@

    ' The panel, with a darker edge and cut corners
    LINE (0, 0)-(W - 1, HEIGHT - 1), DARK&, BF
    LINE (1, 1)-(W - 2, HEIGHT - 3), BLUE&, BF
    FOR i = 0 TO 1
        PSET (i, 0), CLEAR&: PSET (0, i), CLEAR&
        PSET (W - 1 - i, 0), CLEAR&: PSET (W - 1, i), CLEAR&
        PSET (i, HEIGHT - 1), CLEAR&: PSET (0, HEIGHT - 1 - i), CLEAR&
        PSET (W - 1 - i, HEIGHT - 1), CLEAR&: PSET (W - 1, HEIGHT - 1 - i), CLEAR&
    NEXT

    ' An address book: cover, spine, and a person on the page
    LINE (8, 6)-(33, 33), DARK&, BF
    LINE (7, 5)-(31, 31), PAPER&, BF
    LINE (7, 5)-(10, 31), GOLD&, BF
    FOR y = 8 TO 28 STEP 4
        PSET (8, y), DARK&
    NEXT
    CIRCLE (21, 13), 4, INK&
    PAINT (21, 13), INK&, INK&
    CIRCLE (21, 28), 8, INK&, 0, 3.141593
    LINE (13, 28)-(29, 28), INK&
    PAINT (21, 25), INK&, INK&

    ' The name, with a shadow
    COLOR DARK&
    IPRINT (43, 3), "PASIC"
    IPRINT (43, 20), "Address book"
    COLOR GOLD&
    IPRINT (42, 2), "PASIC"
    COLOR WHITE&
    IPRINT (42, 19), "Address book"

    big@ = \IMAGESCALE@(img@, W * 2, HEIGHT * 2, NEAREST)
    \IMAGESAVEALPHA(big@, -1)
    \HEADER("Content-Type: image/png")
    \HEADER("Cache-Control: max-age=3600")
    \IMAGEPNG(big@)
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
