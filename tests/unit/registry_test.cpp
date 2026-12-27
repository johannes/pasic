// Statement registry extensibility (DESIGN.md section 3.2): statements can be
// removed, replaced, and added at runtime without touching the parser.

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "parser/statement_registry.hpp"

namespace {

int failures = 0;

void expect(bool ok, std::string_view what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(what.size()), what.data());
        ++failures;
    }
}

// Parses `src` and returns the AST dump, or "error: <first message>".
std::string parse(std::string_view src, const pasic::parser::StatementRegistry& registry) {
    auto tokens = pasic::lexer::Lexer(src).tokenize();
    if (!tokens) return "error: " + tokens.error().message;
    pasic::parser::Parser parser(std::move(*tokens), registry);
    auto program = parser.parse_program();
    if (!program) return "error: " + program.error().front().message;
    pasic::ast::Printer printer;
    program->print(printer);
    return printer.str();
}

}  // namespace

int main() {
    using namespace pasic::parser;

    StatementRegistry registry;
    register_core_statements(registry);
    expect(parse("GOTO Done\n", registry) == "GOTO Done\n", "core GOTO parses");
    expect(registry.is_reserved("then"), "THEN is reserved (case-insensitive)");

    // Removing a statement un-reserves its keyword: GOTO becomes a SUB call.
    expect(registry.remove("goto"), "remove GOTO");
    expect(!registry.remove("GOTO"), "second remove reports absence");
    expect(parse("GOTO Done\n", registry) == "CALL GOTO Done\n", "GOTO without registry entry");

    // Adding a custom statement.
    registry.add({"HELLO",
                  [](Parser& p, const pasic::lexer::Token& kw) -> pasic::Result<pasic::ast::StmtPtr> {
                      auto stmt = std::make_unique<pasic::ast::PrintStmt>();
                      stmt->loc = kw.loc;
                      PASIC_TRY(auto value, p.parse_expression());
                      stmt->items.push_back({pasic::ast::PrintItem::Kind::Expr, std::move(value)});
                      return stmt;
                  },
                  {"WORLD"}});
    expect(parse("hello 1 + 2\n", registry) == "PRINT (+ 1 2)\n", "custom HELLO statement");
    expect(registry.is_reserved("WORLD"), "custom reserved word");
    expect(parse("X = WORLD\n", registry).starts_with("error: expected expression, found reserved word"),
           "custom reserved word rejected as variable");

    // An empty registry still parses assignments, labels, comments, PHP calls.
    StatementRegistry empty;
    expect(parse("Top:\nX = 1 ' c\n\\FLUSH()\n", empty) == "LABEL Top\nLET X 1\nREM \"c\"\nPHPCALL (\\FLUSH ())\n",
           "keyword-free statements");
    expect(parse("PRINT 1\n", empty) == "CALL PRINT 1\n", "PRINT absent from empty registry");

    if (failures == 0) std::puts("registry_test: all passed");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
