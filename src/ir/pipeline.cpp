#include "ir/pipeline.hpp"

#include "ir/lower.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "parser/statement_registry.hpp"

namespace pasic {

std::expected<ast::Program, std::vector<Diagnostic>> parse_source(std::string_view source) {
    auto tokens = lexer::Lexer(source).tokenize();
    if (!tokens) return std::unexpected(std::vector<Diagnostic>{tokens.error()});
    parser::StatementRegistry registry;
    parser::register_core_statements(registry);
    parser::Parser parser(std::move(*tokens), registry);
    return parser.parse_program();
}

std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(std::string_view source, ir::LowerOptions options) {
    auto program = parse_source(source);
    if (!program) return std::unexpected(std::move(program.error()));
    ir::Lowerer lowerer(options);
    return lowerer.lower(*program);
}

}  // namespace pasic
