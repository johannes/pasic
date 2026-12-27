#pragma once
#include <string>
#include <memory>
#include "../ast/ast.hpp"

namespace pasic::parser {

class Parser {
public:
    Parser() = default;

    // Parses a single BASIC source line; returns AST node using string_view slices of the input.
    std::unique_ptr<pasic::ast::Statement> parse_line(std::string_view line);

    // Parses a complete BASIC buffer; returns AST nodes for all recognized statements (zero-copy over buffer).
    std::vector<std::unique_ptr<pasic::ast::Statement>> parse_program(std::string_view buffer);
};

} // namespace pasic::parser