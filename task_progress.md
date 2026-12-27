# Task progress

See the roadmap in DESIGN.md (§23) and the open decisions (§24).

- [x] Git repository, container build as the calling user, golden-test harness
- [x] Lexer, expression parser, token-based statement registry, block parsing
- [x] Parser for the full V1 statement set (§14.1)
- [x] Minimal IR and lowering (scalars, CONST, operators, PRINT, IF, loops, GOTO, END)
- [x] Runtime library: PRINT formatting, CINT
- [x] PHP 8.4 extension: .bas compile hook, Zend backend, runtime helpers
- [ ] Semantic analysis: DEF*, SUB/FUNCTION, arrays, GOSUB, DATA, intrinsics, overflow checks
- [ ] ON ERROR / RESUME on Zend
- [ ] PHP interop: \ calls, @ values, constants, superglobals, LOAD
- [ ] IR interpreter backend, test host, cross-backend tests
