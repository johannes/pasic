# PASIC

## Step 1: Project Scaffold — BASIC to AST (CLI only, modern C++23)

This project implements a BASIC to AST pipeline using a simple stand-alone command-line tool written in modern C++23.

**Current focus:**
- Parsing a classic BASIC dialect (QBASIC subset) into an Abstract Syntax Tree (AST)
- Stand-alone command-line (CLI) tool, implemented in C++23 (`src/main.cpp`)
- Modular codebase for parser, AST, CLI driver, and future interpreter components (`src/parser/`, `src/ast/`, `src/cli/`, `src/interpreter/`)
- (Optional) Early stub for a minimal AST interpreter

**Current directory layout:**
```
src/
  main.cpp              # Stand-alone entrypoint CLI tool (C++23)
  parser/               # Parser components (planned)
  ast/                  # AST nodes and utilities (planned)
  cli/                  # CLI helpers/utilities (planned)
  interpreter/          # Minimal interpreter stubs (planned)
```

> **Development Note:**  
> Always consult [DESIGN.md](DESIGN.md) before major design or implementation decisions.

**Next steps:**
- Implement BASIC parser in C++23 (QBASIC subset to AST)
- Develop AST interpreter stub (optional)
- Prepare for future PHP/Zend and web integration