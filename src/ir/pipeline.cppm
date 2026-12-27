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

// A source file read for LOAD "x.bas".
struct LoadedSource {
    std::string path;  // resolved; identifies the file for load-once
    std::string text;
};

// Reads the file `name` (as written in LOAD) for the file `from` (a path
// returned earlier, or the main file's path). Returns an error message if
// it cannot be read.
using SourceReader = std::function<std::expected<LoadedSource, std::string>(std::string_view name, std::string_view from)>;

struct CompileInput {
    std::string_view source;
    std::string path;     // the main file, for relative LOAD paths and Module::files
    SourceReader reader;  // empty: LOAD "x.bas" is an error
};

// The source buffer must outlive the returned AST. `file` is stamped into
// every location.
std::expected<ast::Program, std::vector<Diagnostic>> parse_source(std::string_view source, std::uint32_t file = 0);
std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(const CompileInput& input, ir::LowerOptions options = {});
std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(std::string_view source, ir::LowerOptions options = {});

}  // namespace pasic
