# Procedures

## Same as QuickBASIC

```basic
FUNCTION Tax# (amount#, rate#)
    Tax# = amount# * rate# / 100
END FUNCTION

SUB Greet (name$)
    PRINT "Hello, "; name$
END SUB

t# = Tax#(1000, 19)
CALL Greet("World")
Greet "World"
```

- `SUB … END SUB` and `FUNCTION … END FUNCTION`; the suffix of a `FUNCTION`'s name (or `DEFtype`) is its result type.
- A `SUB` is called with `CALL Name(args)` or `Name args`.
- `EXIT SUB` and `EXIT FUNCTION` leave early.
- `STATIC` after the parameter list makes all local variables static.
- Recursion works.
- Parameters can be typed by suffix or with `AS` (`n AS INTEGER`, `r AS Account`). Array parameters are written `a()` or `a() AS INTEGER`.
- **Arguments are passed by reference** when the argument is a variable, an array element, a record field, or a whole array: the procedure can change it. Any other expression, including a variable in parentheses `(x)`, is passed by value.
- `DECLARE SUB` and `DECLARE FUNCTION` lines are accepted and checked against the definitions. They are not needed, because the compiler reads the whole file first.
- `GOSUB label` / `RETURN` work at module level and inside procedures; `RETURN` goes back to the statement after the `GOSUB`, `RETURN label` to the label.
- `DEF FN` functions, in both forms:

    ```basic
    DEF FNsq (x) = x * x
    DEF FNclamp% (v%, lo%, hi%)
        IF v% < lo% THEN FNclamp% = lo%: EXIT DEF
        FNclamp% = v%
        IF v% > hi% THEN FNclamp% = hi%
    END DEF
    PRINT FNsq(3); FNclamp%(50, 0, 10)
    ```

    As in QuickBASIC, the parameters are local and every other variable in the body is the module's, and a `DEF FN` must be in module-level code. Unlike QuickBASIC, it may be used before the line that defines it, and it may call itself.
- `GOTO` cannot jump into or out of a procedure.

## Differences

| Feature | In PASIC |
|---|---|
| `BYVAL`, `SEG`, `CDECL`, `ALIAS` in `DECLARE` | Not supported: they are for procedures written in other languages. To call PHP, see [PHP functions](../extensions/php-functions.md). |
| Procedures in other modules | There is no linker. Put shared procedures in a library file and [`LOAD`](../extensions/load.md) it. |
| Procedure names | Must be unique among all `.bas` files of one PHP request, because every procedure is also a PHP function (below). |

### Procedures are PHP functions

Every `SUB` and `FUNCTION` is also a PHP function named `pasic\` plus its name in lower case without the suffix: `FUNCTION Tax#` is `pasic\tax`. PHP code can call it, pass it as a callback, and inspect it with Reflection. See [Calling PASIC from PHP](../extensions/calling-from-php.md).

Because of this, a procedure name must not already exist as a PHP function. Two `.bas` files that both define `SUB Init`, or a file that is compiled twice, give a compile error that names the first definition.
