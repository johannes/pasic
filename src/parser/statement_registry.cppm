// Statement registry (DESIGN.md section 3.2). Every statement, core or
// extension, is parsed through a registered StatementType; the parser has no
// hard-coded statement keywords. Only assignment, implicit SUB calls, labels,
// comments, and PHP call statements are recognized without a keyword.

module;
export module pasic.parser:registry;

import std;

export import pasic.ast;
export import pasic.common;
export import pasic.lexer;

export namespace pasic::parser {

class Parser;

// Called with the statement's keyword token already consumed.
using StatementParseFn = std::function<Result<ast::StmtPtr>(Parser&, const lexer::Token& keyword)>;

struct StatementType {
    std::string keyword;                  // upper case, e.g. "PRINT"
    StatementParseFn parse;
    std::vector<std::string> reserved;    // further words this statement reserves (e.g. "THEN")
    // A soft keyword is not reserved, and starts the statement only when no
    // '=' follows it: `name = 1` stays an assignment, `NAME a$ AS b$` a
    // statement. For statements added after programs could use the word as
    // a variable or record field (NAME, FILES, ...).
    bool soft = false;
};

class StatementRegistry {
public:
    StatementRegistry();

    // Adds a statement type, replacing any existing one with the same keyword.
    void add(StatementType type);
    // Removes a statement type; returns false if it was not registered.
    bool remove(std::string_view keyword);

    const StatementType* find(std::string_view keyword) const;  // case-insensitive
    // Reserved words cannot be used as variable or label names.
    bool is_reserved(std::string_view word) const;               // case-insensitive

private:
    void rebuild_reserved();

    std::map<std::string, StatementType, std::less<>> types_;
    std::set<std::string, std::less<>> reserved_;
};

// Registers the V1 statement set (DESIGN.md section 14.1) plus diagnostics
// for excluded (14.8) and not-yet-supported (14.2) statements.
void register_core_statements(StatementRegistry& registry);
// Graphics statements (designs/GRAPHICS.md); called by register_core_statements.
void register_graphics_statements(StatementRegistry& registry);

}  // namespace pasic::parser
