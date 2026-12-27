# Task progress

See the roadmap in DESIGN.md (§23) and the open decisions (§24).

- [x] Git repository, container build as the calling user, golden-test harness
- [x] Lexer, expression parser, token-based statement registry, block parsing
- [x] Parser for the full V1 statement set (§14.1)
- [x] Minimal IR and lowering (scalars, CONST, operators, PRINT, IF, loops, GOTO, END)
- [x] Runtime library: PRINT formatting, CINT
- [x] PHP 8.4 extension: .bas compile hook, Zend backend, runtime helpers
- [x] Semantic analysis: DEF*, SUB/FUNCTION (by-reference arguments), SHARED, arrays (static, dynamic, implicit), GOSUB, ON GOTO/GOSUB, SELECT CASE, DATA, intrinsics
- [x] ON ERROR / RESUME / RESUME NEXT / RESUME label on Zend, also for errors inside procedures
- [x] V2 records (TYPE), fixed-length strings, REDIM, file I/O on PHP streams (sequential and random access with FIELD/LSET/GET/PUT)
- [x] PRINT USING, WRITE, INPUT/LINE INPUT (keyboard and files), TAB/SPC
- [x] Console capability for the PHP CLI (§14.9): screen, keyboard, printer, DOS memory, CALL ABSOLUTE subset
- [x] QBasic's MONEY.BAS runs end to end (tests/money, needs tests/money/fetch.sh)
- [x] STATIC variables (statement, SUB/FUNCTION ... STATIC)
- [x] PLAY, SOUND, PLAY(n), BEEP with audio output through miniaudio (vendored; SBOM in sbom.cdx.json)
- [x] QBasic's NIBBLES.BAS runs end to end (tests/nibbles)
- [x] Ninja-only build; ./pasic-run wrapper
- [x] C++20 modules with `import std;` (libc++, statically linked into pasic.so)
- [x] Gaps: MID$ statement, REDIM PRESERVE, ERASE, BINARY files (GET/PUT with variables, SEEK, LOC, INPUT$), `INPUT` "Redo from start", integer overflow (error 6) for + - * and negation
- [x] Terminal and ANSI console on Windows (virtual-terminal console mode; compiled with mingw-w64, not run); audio already covers macOS and Windows
- [x] PasicArray wrapper for PHP-visible arrays (§12.1)
- [x] PHP interop: \ calls, @ values, constants (folded or looked up), superglobals, ENVIRON$, COMMAND$, LOAD (.php at run time, .bas libraries at compile time)
- [x] IR interpreter backend (`pasic --run`), test host, cross-backend golden tests (`interp/`)
- [ ] Zend host on Windows (POSIX calls in php_pasic.cpp)
- [x] Class constants in CONST (`\Cls::NAME`, `\Ns\Cls::NAME`, `::class`)
- [x] SWAP of two plain variables lost the first value (fixed; tests/zend/swap.bas)
- [x] Procedures report their END line to PHP (Reflection getEndLine, stack traces)
- [x] FOREACH (BASIC arrays and PHP arrays/Traversables), METHOD, NEW (docs/FOREACH.md, docs/METHOD.md); example examples/addressbook.bas (PDO + SQLite)
- [ ] FOREACH on native Zend FE_* opcodes (performance; measure first)
- [ ] Reading one element of an @ array by key (e.g. ITEM$(row@, "city")), building PHP arrays without helpers
