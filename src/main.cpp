// Standalone PASIC front-end tool (DESIGN.md section 21.3).
//
//   pasic [--tokens | --ast | --ir] file.bas
//
// --ast (default) prints the syntax tree, --tokens the token stream, and
// --ir the intermediate representation.
// Diagnostics go to stderr as "file:line:col: error: message"; exit code 1.

#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

#include "ast/ast.hpp"
#include "ir/lower.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "parser/statement_registry.hpp"

namespace {

void dump_tokens(const std::vector<pasic::lexer::Token>& tokens) {
    using pasic::lexer::TokenKind;
    for (const auto& t : tokens) {
        std::string line = std::format("{}:{}{} {}", t.loc.line, t.loc.column, t.line_start ? "^" : "",
                                       pasic::lexer::token_kind_name(t.kind));
        switch (t.kind) {
            case TokenKind::Identifier:
                line += std::format(" {}{}", t.text, pasic::lexer::suffix_text(t.suffix));
                break;
            case TokenKind::Integer:
                line += std::format(" {} = {}", t.text, t.int_value);
                break;
            case TokenKind::Float:
                line += std::format(" {} = {}", t.text, t.float_value);
                break;
            case TokenKind::String:
            case TokenKind::Comment:
            case TokenKind::DataText:
                line += std::format(" \"{}\"", t.body);
                break;
            default:
                break;
        }
        std::cout << line << '\n';
    }
}

int usage() {
    std::cerr << "usage: pasic [--tokens | --ast | --ir] file.bas\n";
    return 2;
}

}  // namespace

int main(int argc, char* argv[]) {
    std::string_view mode = "--ast";
    std::string_view path;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--tokens" || arg == "--ast" || arg == "--ir") {
            mode = arg;
        } else if (arg.starts_with("--")) {
            return usage();
        } else if (path.empty()) {
            path = arg;
        } else {
            return usage();
        }
    }
    if (path.empty()) return usage();

    std::ifstream file{std::string(path), std::ios::binary};
    if (!file) {
        std::cerr << std::format("{}: error: cannot open file\n", path);
        return 1;
    }
    // The source buffer must outlive tokens and AST, which reference it.
    std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    auto tokens = pasic::lexer::Lexer(source).tokenize();
    if (!tokens) {
        std::cerr << pasic::format_diagnostic(path, tokens.error()) << '\n';
        return 1;
    }
    if (mode == "--tokens") {
        dump_tokens(*tokens);
        return 0;
    }

    pasic::parser::StatementRegistry registry;
    pasic::parser::register_core_statements(registry);
    pasic::parser::Parser parser(std::move(*tokens), registry);
    auto program = parser.parse_program();
    if (!program) {
        for (const auto& d : program.error()) {
            std::cerr << pasic::format_diagnostic(path, d) << '\n';
        }
        return 1;
    }
    if (mode == "--ir") {
        pasic::ir::Lowerer lowerer(pasic::ir::LowerOptions{.console = true});
        auto module = lowerer.lower(*program);
        if (!module) {
            for (const auto& d : module.error()) {
                std::cerr << pasic::format_diagnostic(path, d) << '\n';
            }
            return 1;
        }
        std::cout << pasic::ir::print(*module);
        return 0;
    }
    pasic::ast::Printer printer;
    program->print(printer);
    std::cout << printer.str();
    return 0;
}
