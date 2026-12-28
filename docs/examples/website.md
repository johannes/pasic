# Example: an address book website

`examples/website/` is a small web application written entirely in PASIC. It lists people, shows one person's address, and adds new addresses through a form. The data is kept in an SQLite database file.

| File | Purpose |
|---|---|
| `app.bas` | The whole application, about 250 lines of BASIC |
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

Without the container, with PHP 8.4, `pdo_sqlite`, and the extension built:

```sh
php -d extension=build/src/pasic.so -S localhost:8080 examples/website/app.bas
```

The first request creates `examples/website/addresses.db` with five sample people. Addresses you add stay in that file across server restarts. Delete the file to start again with the sample data.

## The pages

| URL | Page |
|---|---|
| `/` | The list of people, sorted by name |
| `/?action=show&id=3` | One address. An unknown id gives a 404 page. |
| `/?action=add` | The form for a new address. It posts back to the same URL. |
| `/style.css` | The stylesheet |

## How it works

### One BASIC file per request

PHP's built-in web server runs a *router script* for every request. Here the router script is `app.bas` itself: the extension compiles it like a PHP file, and it runs from the top for each request. The module-level code looks at the request and decides what to do:

```basic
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
```

`GET$`, `POST$`, and `SERVER$` read the request ([Request and environment data](../extensions/php-variables.md)). A missing parameter gives `""`, so `/` ends up in `CASE ELSE`.

The stylesheet is served by BASIC too, with two PHP calls:

```basic
IF \PARSE_URL$(SERVER$("REQUEST_URI"), URLPATH) = "/style.css" THEN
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
METHOD db@, "exec", "CREATE TABLE IF NOT EXISTS people (id INTEGER PRIMARY KEY, name TEXT NOT NULL, ...)"
```

- `SERVER$("SCRIPT_FILENAME")` is the path of `app.bas`, so the file is found wherever the server was started.
- With `ERRMODE_EXCEPTION`, an SQL error is a PHP exception, which ends the request with an error message (or could be trapped with `ON ERROR`).
- `CREATE TABLE IF NOT EXISTS` and a `COUNT(*)` check make sure the sample people are inserted only into a new, empty database. They come from `DATA` lines, read with `RESTORE People` and `READ`.
- The connection closes at the end of each request, when `db@` goes away. Because the data is in a file, any PHP server works, also PHP-FPM with several worker processes. The directory must be writable by the server's user.

### Listing: columns bound to `@` variables

The list binds the result columns to `@` variables, which PDO fills on every `fetch`:

```basic
q@ = METHOD@(db@, "query", "SELECT id, name, city, country FROM people ORDER BY name COLLATE NOCASE")
METHOD q@, "bindColumn", 1, id@
METHOD q@, "bindColumn", 2, name@
...
DO WHILE METHOD%(q@, "fetch", BOUND)
    id = id@
    name$ = name@: city$ = city@: country$ = country@
    PRINT "<tr><td><a href='/?action=show&amp;id="; N$(id); "'>"; H$(name$); "</a></td>";
    ...
LOOP
```

`fetch` returns `true` while there are rows, which `METHOD%` turns into -1, so `DO WHILE` works as usual. Assigning `name@` to `name$` converts the PHP value. A `NULL` column becomes `""`.

### Showing one address: FOREACH over a row

The detail page uses a prepared statement and fetches the row as a PHP array of column names and values. [`FOREACH`](../extensions/foreach.md) walks the array and stores the values in a BASIC array in column order:

```basic
row@ = METHOD@(q@, "fetch", ASSOC)
IF NOT \IS_ARRAY%(row@) THEN
    \HTTP_RESPONSE_CODE(NOTFOUND)
    ...
END IF

DIM v$(1 TO FIELDS)
FOREACH c$, value$ IN row@
    i = FieldIndex(c$)
    IF i THEN v$(i) = value$
NEXT
```

`fetch` returns `false` when there is no such row, so `\IS_ARRAY%` tells the two cases apart. The status code must be set before the first `PRINT`, as with any HTTP header.

### Adding an address: post, redirect, get

The form posts to `/?action=add`. `SaveAddress` reads and trims the fields, then checks them:

```basic
IF v$(1) = "" THEN
    AddForm v$(), "Please enter a name."
ELSEIF v$(6) <> "" AND NOT \IS_STRING%(\FILTER_VAR@(v$(6), VALIDEMAIL)) THEN
    AddForm v$(), "That e-mail address does not look right."
ELSE
    id = InsertPerson(db@, v$())
    \HEADER("Location: /?action=show&id=" + N$(id), -1, SEEOTHER)
END IF
```

- When a check fails, the form is shown again with the values that were entered, so nothing has to be typed twice.
- PHP's `filter_var()` returns the address, or `false` when it is not valid. `\FILTER_VAR@` keeps the result as it is, and `\IS_STRING%` tests it.
- After a successful save, a `303 See Other` redirect sends the browser to the new address's page. Reloading that page does not post the form again. The `-1` is PHP's `true` for `header()`'s `$replace` parameter.

`InsertPerson` binds the seven values with `bindValue` in a loop and returns `lastInsertId`, which `METHOD%` converts from PHP's string to an integer.

## Ideas for extending it

- Edit and delete addresses: an `UPDATE` or `DELETE` statement with `bindValue`, behind `?action=edit` and a form that posts.
- Search: `GET$("q")` and `WHERE name LIKE ?`.
- Another database: change the DSN in `OpenDatabase@`, for example to `mysql:host=…;dbname=…`, and pass a user and password to `NEW@`.
