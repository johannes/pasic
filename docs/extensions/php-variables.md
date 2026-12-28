# Request and environment data

PASIC programs read PHP's global variables, the request data of a web page, and the environment through typed helper functions. The suffix is the type of the result, as for PHP calls.

```basic
name$ = GET$("name", "anonymous")      ' $_GET['name'], or "anonymous"
page% = GET%("page", 1)
email$ = POST$("email")
theme$ = COOKIE$("theme", "light")
agent$ = SERVER$("HTTP_USER_AGENT")
home$ = ENVIRON$("HOME")
debug% = ENVIRON%("APP_DEBUG", 0)
config@ = GLOBAL@("config")             ' a PHP global variable, kept as is
```

| Helper | Reads |
|---|---|
| `GET` | `$_GET`, the query string |
| `POST` | `$_POST`, the submitted form |
| `COOKIE` | `$_COOKIE` |
| `SERVER` | `$_SERVER` |
| `GLOBAL` | A PHP global variable (`$GLOBALS`) |
| `ENVIRON` | The environment of the process |

Each helper takes the suffixes `$`, `%`, `&`, `!`, `#`, and `@` (`ENVIRON` all but `@`), the name of the entry, and an optional default value.

## Rules

- A missing entry or `null` gives the default, or without one 0, `""`, or `null`.
- An empty string requested as a number also gives the default (a form field left empty).
- Anything else converts by the [result rules for PHP calls](php-functions.md#results): `GET%("page")` with `?page=abc` is error 13, and so is an array (`?tag[]=a`) requested as a string. Use the `@` form for values that may be arrays, and read their elements with [`ITEM`](arrays.md): `ITEM$(GET@("tag"), 0)`.
- PHP Booleans become -1 and 0.

## ENVIRON$ and COMMAND$

`ENVIRON$` keeps QuickBASIC's forms: `ENVIRON$("PATH")`, and `ENVIRON$(n)` for the n-th `NAME=value` entry. PASIC adds the other suffixes and the default value. It reads the server's environment first and then `getenv()`; `$_ENV` is not used.

`COMMAND$` gives the arguments after the program name on the command line, with their case kept. On a web server it is empty.

## Writing

There are no helpers for writing. Module-level variables of a program are PHP globals of the same name (for example `$GLOBALS['TOTAL%']`), so PHP code can read them. To set PHP state, call PHP functions: `\SETCOOKIE("theme", "dark")`, `\HEADER("Content-Type: text/plain")`.
