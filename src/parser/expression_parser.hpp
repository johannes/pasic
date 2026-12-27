#pragma once
#include "../ast/ast.hpp"
#include <string_view>

namespace pasic::parser {

pasic::ast::ExpressionPtr parse_expression(std::string_view expr);

// Parses a variable name and optional suffix (%, $, !)
inline pasic::ast::Variable parse_variable(std::string_view tok) {
    size_t name_len = tok.find_first_of("%$!");
    if (name_len == std::string_view::npos)
        return pasic::ast::Variable(tok, {});
    return pasic::ast::Variable(tok.substr(0, name_len), tok.substr(name_len));
}
} // namespace pasic::parser