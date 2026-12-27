# Task progress

See the roadmap in DESIGN.md (§23) and the open decisions (§24).

- [x] Git repository, container build as the calling user, golden-test harness
- [x] Lexer with source locations (§3.1, §4, §5.1)
- [x] Expression parser with QuickBASIC precedence and both meanings of `\`
- [x] Token-based statement registry; generic block parsing with error recovery
- [x] Parser for the full V1 statement set (§14.1)
- [ ] Semantic analysis: symbols, scopes, types, labels
- [ ] IR design and lowering
- [ ] Runtime library, host interface, IR interpreter
- [ ] Zend backend and PHP extension
