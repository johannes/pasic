// Front-end pipeline shared by the CLI and the backends:
// source -> tokens -> AST -> IR (DESIGN.md section 19, steps 1-5).

module;
export module pasic.ir:pipeline;

import std;

export import pasic.ast;
export import pasic.common;
import :ir;
import :lower;

export namespace pasic {

// The source buffer must outlive the returned AST.
std::expected<ast::Program, std::vector<Diagnostic>> parse_source(std::string_view source);
std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(std::string_view source,
                                                                ir::LowerOptions options = {});

}  // namespace pasic
