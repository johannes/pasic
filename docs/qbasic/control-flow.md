# Control flow

## Same as QuickBASIC

| Statement | Forms |
|---|---|
| `IF` | Single-line `IF cond THEN stmts [ELSE stmts]`, `IF cond THEN 100` / `IF cond GOTO label`; block `IF … ELSEIF … ELSE … END IF` |
| `SELECT CASE` | `CASE x`, `CASE a, b, c`, `CASE a TO b`, `CASE IS < x`, `CASE ELSE`, `END SELECT`; numeric and string selectors |
| `FOR` | `FOR i = a TO b [STEP s]` … `NEXT [i]`; `NEXT j, i` closes two loops |
| `WHILE` | `WHILE cond` … `WEND` |
| `DO` | `DO [WHILE|UNTIL cond]` … `LOOP [WHILE|UNTIL cond]` |
| Leaving | `EXIT FOR`, `EXIT DO`, `EXIT SUB`, `EXIT FUNCTION` |
| Jumps | `GOTO`, `GOSUB` / `RETURN`, `ON n GOTO l1, l2, …`, `ON n GOSUB …` |
| Ending | `END`, `STOP`, `SYSTEM` |
| Random numbers | `RANDOMIZE [seed]` |

`GOTO` and `GOSUB` targets can be labels or line numbers.

## Differences

### END, STOP, and SYSTEM

All three end the program. `STOP` does not enter a debugger, and `SYSTEM` is the same as `END`. When a `.bas` file was included from PHP, `END` ends that file's module-level code, like a `return` from an included PHP file: the PHP script that included it continues.

### RANDOMIZE and RND

- `RANDOMIZE` without an argument seeds from `TIMER`. It does not ask "Random-number seed (-32768 to 32767)?".
- The random-number generator is not QuickBASIC's, so the sequence for a given seed is different. Programs that rely on a particular sequence ("level 3 always looks the same") behave differently.
- `RND`, `RND(1)`, `RND(0)` (repeat the last number), and `RND(-n)` (reseed) work as in QuickBASIC.

### FOREACH

PASIC adds a loop over arrays and PHP collections: `FOREACH [key,] value IN source` … `NEXT`. See [FOREACH](../extensions/foreach.md).

### Event trapping

`ON KEY`, `ON TIMER`, `ON PLAY`, `ON PEN`, `ON STRIG`, `ON COM`, and their `… ON`/`OFF`/`STOP` statements are not supported. See [Not supported](unsupported.md).
