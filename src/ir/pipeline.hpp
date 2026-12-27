#pragma once
// Front-end pipeline shared by the CLI and the backends:
// source -> tokens -> AST -> IR (DESIGN.md section 19, steps 1-5).

#include <expected>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "common/diagnostic.hpp"
#include "ir/ir.hpp"
#include "ir/lower.hpp"

namespace pasic {

// The source buffer must outlive the returned AST.
std::expected<ast::Program, std::vector<Diagnostic>> parse_source(std::string_view source);
std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(std::string_view source,
                                                                ir::LowerOptions options = {});

}  // namespace pasic
