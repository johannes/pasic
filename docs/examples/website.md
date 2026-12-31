# Example: an address book website

`examples/website/` is a small web application written entirely in PASIC. It lists people, shows one person's address, and adds new addresses through a form. The data is kept in an SQLite database file, and the logo in the page header is drawn by BASIC on each request.

| File | Purpose |
|---|---|
| `app.bas` | The whole application, about 460 lines of BASIC |
| `style.css` | The stylesheet, which `app.bas` serves itself |
| `serve` | Starts the site in the dev container |
| `addresses.db` | The database, created by the first request (not in the repository) |

## Running it

In the dev container (after `make image` and `make build`):

```sh
examples/website/serve              # http://localhost:8080/
PORT=8000 examples/website/serve    # another port
BIND=0.0.0.0 examples/website/serve # reachable from other machines
```

Stop it with Ctrl-C. `serve` calls `pasic-run --port 8080 -S 0.0.0.0:8080 app.bas`. The `--port` option of `pasic-run` publishes the container's port on `localhost` only, unless an address is given (`--port 0.0.0.0:8080`).

Without the container, with PHP 8.4, `pdo_sqlite`, `gd`, `intl`, and the extension built:

```sh
php -d extension=build/src/pasic.so -S localhost:8080 examples/website/app.bas
```

The first request creates `examples/website/addresses.db` with five sample people. Addresses you add stay in that file across server restarts. Delete the file to start again with the sample data.

## The pages

| Request | Page |
|---|---|
| `GET /` | The list of people, sorted by name |
| `GET /address/clara-jensen` | One address. An unknown name gives a 404 page. |
| `GET /new` | The form for a new address |
| `POST /address` | Saves a new address and redirects to its page |
| `GET /style.css` | The stylesheet |
| `GET /logo.png` | The logo, drawn on each request |
| `GET /phpinfo` | PHP's `phpinfo()`, inside the site's page |
| `GET /extension` | The pasic extension, as PHP's Reflection API describes it |

Any other path is a 404 page, and `GET /address` is a 405 (`Allow: POST`).

## How it works

### A guard against PHP without PASIC

The first line of `app.bas` is PHP:

```basic
<?php http_response_code(500); exit("This program requires PASIC.\n"); __halt_compiler(); ?>
```

If the server runs PHP without the extension, PHP would send `app.bas` as text, with the source code and anything in it. With this line, PHP answers `500 Internal Server Error` with the message and stops reading the file. PASIC skips the line ([A PHP guard header](../qbasic/source.md#a-php-guard-header)).

### One BASIC file per request

PHP's built-in web server runs a *router script* for every request, whatever its path. Here the router script is `app.bas` itself: the extension compiles it like a PHP file, and it runs from the top for each request. The module-level code takes the path of the URL, without the query string, and the request method, and decides what to do:

```basic
path$ = \PARSE_URL$(SERVER$("REQUEST_URI"), URLPATH)
method$ = SERVER$("REQUEST_METHOD")
...
IF path$ = "/" THEN
    ListPeople db@
ELSEIF path$ = "/new" THEN
    DIM empty$(1 TO FIELDS)
    AddForm empty$(), ""
ELSEIF path$ = "/address" THEN
    IF method$ = "POST" THEN
        SaveAddress db@
    ELSE
        ...                              ' 405 Method Not Allowed
    END IF
ELSEIF LEFT$(path$, 9) = "/address/" THEN
    ShowPerson db@, MID$(path$, 10)
ELSE
    NotFound "There is no page at this address."
END IF
```

`SERVER$` and `POST$` read the request ([Request and environment data](../extensions/php-variables.md)). Behind another web server, such as nginx with PHP-FPM, the same URLs need a rewrite rule that sends every request to `app.bas`.

The stylesheet is served by BASIC too, with two PHP calls:

```basic
IF path$ = "/style.css" THEN
    \HEADER("Content-Type: text/css")
    \READFILE(\DIRNAME$(SERVER$("SCRIPT_FILENAME")) + "/style.css")
    END
END IF
```

### Output is HTML

`PRINT` writes the response. The program prints HTML with single-quoted attributes, because BASIC strings have no escape for `"`. Every value from the database or the request goes through a small function that escapes HTML:

```basic
FUNCTION H$ (text$)
    H$ = \HTMLSPECIALCHARS$(text$)
END FUNCTION
```

A second helper, `N$`, turns a number into text without the leading space that `PRINT` and `STR$` add to positive numbers.

### The database file

Every request opens the database file next to `app.bas`. SQLite creates the file if it does not exist:

```basic
file$ = \DIRNAME$(SERVER$("SCRIPT_FILENAME")) + "/addresses.db"
db@ = NEW@("PDO", "sqlite:" + file$)
METHOD db@, "setAttribute", ERRMODE, EXCEPTIONS
METHOD db@, "exec", "CREATE TABLE IF NOT EXISTS people (id INTEGER PRIMARY KEY, slug TEXT NOT NULL UNIQUE, name TEXT NOT NULL, ...)"
```

- `SERVER$("SCRIPT_FILENAME")` is the path of `app.bas`, so the file is found wherever the server was started.
- With `ERRMODE_EXCEPTION`, an SQL error is a PHP exception, which ends the request with an error message (or could be trapped with `ON ERROR`).
- `CREATE TABLE IF NOT EXISTS` and a `COUNT(*)` check make sure the sample people are inserted only into a new, empty database. They come from `DATA` lines, read with `RESTORE People` and `READ`.
- `slug` is the last part of the person's URL ([below](#urls-from-names)).
- The connection closes at the end of each request, when `db@` goes away. Because the data is in a file, any PHP server works, also PHP-FPM with several worker processes. The directory must be writable by the server's user.

### Listing: columns bound to `@` variables

The list binds the result columns to `@` variables, which PDO fills on every `fetch`:

```basic
q@ = METHOD@(db@, "query", "SELECT slug, name, city, country FROM people ORDER BY name COLLATE NOCASE")
METHOD q@, "bindColumn", 1, slug@
METHOD q@, "bindColumn", 2, name@
...
DO WHILE METHOD%(q@, "fetch", BOUND)
    PRINT "<tr><td><a href='/address/"; H$(slug@); "'>"; H$(name@); "</a></td>";
    ...
LOOP
```

`fetch` returns `true` while there are rows, which `METHOD%` turns into -1, so `DO WHILE` works as usual. `H$` takes a string, so `H$(name@)` converts the PHP value as `name$ = name@` would, and a `NULL` column becomes `""`.

### Showing one address: a row as a record

A person is a record, with a field for every column of the table:

```basic
TYPE Person
    id AS LONG
    slug AS STRING * 80
    name AS STRING * 60
    ...
    phone AS STRING * 30
END TYPE
CONST PERSONCLASS$ = \pasic\Person::class
```

Every `TYPE` is a PHP class, `pasic\Person`, so PDO can fill one ([Records in PHP](../extensions/records.md)). The detail page looks the person up by the slug from the URL with a prepared statement and fetches the row with `fetchObject`:

```basic
DIM p AS Person
...
row@ = METHOD@(q@, "fetchObject", PERSONCLASS$)
IF NOT \IS_OBJECT%(row@) THEN
    NotFound "There is no such address."
    EXIT SUB
END IF
p = row@

PageStart RTRIM$(p.name)
PRINT "<dl>"
Detail 2, p.street
```

- PDO sets the fields by column name, so `SELECT *` works: the columns are named like the fields.
- `fetchObject` returns `false` when there is no such row, so `\IS_OBJECT%` tells the two cases apart. `NotFound` sets the status code 404 before its first `PRINT`, as with any HTTP header.
- `p = row@` copies the fields into the record `p`. A value that is not a `pasic\Person` would be error 13.
- The fields are fixed-length strings, padded with spaces, so `RTRIM$` removes the padding. `Detail` prints a line of the address only if it has a value.

### Adding an address: post, redirect, get

`/new` shows the form, which posts to `/address`. `SaveAddress` reads and trims the fields, then checks them:

```basic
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
```

- The fields of a `Person` have fixed lengths. The form's `maxlength` attributes come from the same `DATA` as the column names, and the server checks them too, because a browser does not have to follow them: a value that is too long would be cut by the record.
- When a check fails, the form is shown again, with status 422 and the values that were entered, so nothing has to be typed twice.
- PHP's `filter_var()` returns the address, or `false` when it is not valid. `\FILTER_VAR@` keeps the result as it is, and `\IS_STRING%` tests it.
- After a successful save, a `303 See Other` redirect sends the browser to the new address's page. Reloading that page does not post the form again. The `-1` is PHP's `true` for `header()`'s `$replace` parameter.

`InsertPerson$` passes the slug and the seven values to `execute` as one PHP array, and returns the slug, for the redirect:

```basic
METHOD insert@, "execute", \ARRAY_MERGE@(ARRAY@(slug$), TOARRAY@(v$()))
```

`TOARRAY@(v$())` copies the BASIC array into a PHP array whose keys are the subscripts, 1 to 7. PHP's `array_merge` numbers the elements of the two arrays from 0, as `execute` wants them for its `?` placeholders ([PHP arrays](../extensions/arrays.md)).

### URLs from names

A person's URL is made from the name, so it can be read and typed: `/address/clara-jensen`. `UrlName$` uses two PHP functions:

```basic
FUNCTION UrlName$ (text$)
    s$ = \TRANSLITERATOR_TRANSLITERATE$("Any-Latin; Latin-ASCII; Lower()", text$)
    s$ = \TRIM$(\PREG_REPLACE$("/[^a-z0-9]+/", "-", s$), "-")
    IF s$ = "" THEN s$ = "person"
    UrlName$ = s$
END FUNCTION
```

- The ICU transliterator of the `intl` extension turns any script into lower-case ASCII: "Søren Ørsted" becomes `soren-orsted`, and Japanese or Greek names are spelled in Latin letters.
- Every run of other characters becomes one `-`, and `TRIM$` with PHP's second argument removes them from the ends.

Two people can have the same name, so `InsertPerson$` checks whether the slug is taken and adds `-2`, `-3`, and so on until it is free. The `UNIQUE` constraint on the column makes sure that no two rows end up with the same URL.

The function is not called `Slug$`, because, as in QuickBASIC, a function and a variable (`slug$`) cannot have the same name.

### The logo: graphics into a PHP image

The header of every page shows `/logo.png`, and `app.bas` draws it for each request with QuickBASIC's graphics statements:

![The address book's logo](website-logo.png)

`SUB Logo` asks PHP for a 150×40 true-colour image and makes it the screen with `SCREEN IMAGE`. From there on it is QuickBASIC: `LINE … BF` for the panel and the book, `CIRCLE` and `PAINT` for the person on the page, and `IPRINT` for the name, drawn twice for a shadow. Colours are `&HRRGGBB` values on a true-colour image:

```basic
img@ = \IMAGECREATETRUECOLOR@(W, HEIGHT)
SCREEN IMAGE img@
LINE (0, 0)-(W - 1, HEIGHT - 1), DARK&, BF
...
CIRCLE (21, 13), 4, INK&
PAINT (21, 13), INK&, INK&
...
COLOR GOLD&
IPRINT (42, 2), "PASIC"
```

The image is PHP's, so PHP finishes the job: `\IMAGESCALE@` doubles it without smoothing (`\IMG_NEAREST_NEIGHBOUR`), which keeps the pixels sharp, and `\IMAGEPNG` sends it after the `Content-Type` header:

```basic
big@ = \IMAGESCALE@(img@, W * 2, HEIGHT * 2, NEAREST)
\IMAGESAVEALPHA(big@, -1)
\HEADER("Content-Type: image/png")
\IMAGEPNG(big@)
```

The corners are set to `&H7F000000`, GD's fully transparent colour, and `\IMAGESAVEALPHA` keeps the transparency in the PNG. The text is in PASIC's own font with the DOS characters ([Graphics](../qbasic/graphics.md#iprint)). Graphics need PHP's gd extension; without it, the program does not compile.

### PHP about itself: phpinfo() and Reflection

The footer links to two pages that show the server's PHP and the pasic extension. They show the configuration to anyone, which is fine for a development server but not for a public one.

`/phpinfo` calls PHP's `phpinfo()`. It prints a complete HTML document with its own styles, so `PhpInfo` catches the output with PHP's output buffering and prints only what is between `<body>` and `</body>`, inside the site's own page. `style.css` gives the tables the site's look, and a `STR_REPLACE` marks the pasic section's heading so that it stands out:

```basic
\OB_START
\PHPINFO
info$ = \OB_GET_CLEAN$()
first = INSTR(info$, "<body>")
last = INSTR(info$, "</body>")
body$ = MID$(info$, first + 6, last - first - 6)
```

`/extension` asks PHP's Reflection API about the extension that runs the program. A `ReflectionExtension` object gives the name, version, functions, classes, dependencies, and ini settings, which `FOREACH` walks:

```basic
ext@ = NEW@("ReflectionExtension", "pasic")
Fact "Version", METHOD$(ext@, "getVersion")
FOREACH dep$, kind$ IN METHOD@(ext@, "getDependencies")
    ...
NEXT
```

Below the summary is the text that `ReflectionExtension::__toString()` writes, in a `<pre>` block. `Highlight$` escapes it for HTML and then wraps its parts in `<span>`s with `\PREG_REPLACE$`: section headings, keywords, `<internal:pasic>` tags, function names, parameters, and strings each get a colour from `style.css`. The `class` attributes it adds have no quotes, so the pattern for `'strings'` cannot match inside them.

The dump lists every function in `PASIC\Runtime`: these are the runtime helpers that the compiled program calls ([How it works](../how-it-works.md)).

## Ideas for extending it

- Edit and delete addresses: an `UPDATE` or `DELETE` statement with `execute`, behind `/address/<name>/edit` and a form that posts to `/address/<name>`.
- Search: `GET /?q=…`, read with `GET$("q")`, and `WHERE name LIKE ?`.
- A chart: the number of people per country as bars, drawn with `LINE … BF` into an image like the logo.
- Another database: change the DSN in `OpenDatabase@`, for example to `mysql:host=…;dbname=…`, and pass a user and password to `NEW@`.
