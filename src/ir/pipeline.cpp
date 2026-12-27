module;
module pasic.ir;

import std;

import :pipeline;
import :lower;
import pasic.lexer;
import pasic.parser;

namespace pasic {

std::expected<ast::Program, std::vector<Diagnostic>> parse_source(std::string_view source, std::uint32_t file) {
    auto tokens = lexer::Lexer(source, file).tokenize();
    if (!tokens) return std::unexpected(std::vector<Diagnostic>{tokens.error()});
    parser::StatementRegistry registry;
    parser::register_core_statements(registry);
    parser::Parser parser(std::move(*tokens), registry);
    return parser.parse_program();
}

namespace {

bool is_bas(std::string_view path) {
    if (path.size() < 4) return false;
    std::string ext = to_upper(path.substr(path.size() - 4));
    return ext == ".BAS";
}

// LOAD "x.bas" (DESIGN.md section 16): the file's declarations are spliced
// in at the LOAD statement, once per file. Loaded files are libraries: only
// declarations and procedures, so all executable code stays in procedures
// of the file it was written in.
class Loader {
public:
    explicit Loader(const CompileInput& input) : input_(input) { files_.push_back(input.path); }

    std::vector<std::string> files() { return std::move(files_); }
    std::vector<std::unique_ptr<std::string>> buffers() { return std::move(buffers_); }

    // Expands the LOADs at the top level of `body` (from file `file`).
    std::vector<Diagnostic> expand(ast::StmtList& body, std::uint32_t file) {
        std::vector<Diagnostic> errors;
        ast::StmtList out;
        for (auto& s : body) {
            auto* load = dynamic_cast<ast::LoadStmt*>(s.get());
            if (!load || !is_bas(load->path)) {
                if (file != 0 && !allowed_in_library(*s)) {
                    errors.push_back(Diagnostic{s->loc,
                                                "a loaded .bas file may only contain SUB, FUNCTION, DECLARE, TYPE, CONST, "
                                                "DEFtype, DIM SHARED, and LOAD",
                                                files_[file]});
                    continue;
                }
                out.push_back(std::move(s));
                continue;
            }
            auto loaded = load_one(*load, file, errors);
            for (auto& l : loaded) out.push_back(std::move(l));
        }
        body = std::move(out);
        return errors;
    }

private:
    static bool allowed_in_library(const ast::Statement& s) {
        if (auto* d = dynamic_cast<const ast::DimStmt*>(&s)) return d->shared && !d->redim;
        return dynamic_cast<const ast::ProcedureStmt*>(&s) || dynamic_cast<const ast::DeclareStmt*>(&s) ||
               dynamic_cast<const ast::TypeStmt*>(&s) || dynamic_cast<const ast::ConstStmt*>(&s) ||
               dynamic_cast<const ast::DefTypeStmt*>(&s) || dynamic_cast<const ast::RemStmt*>(&s) ||
               dynamic_cast<const ast::LoadStmt*>(&s);
    }

    ast::StmtList load_one(const ast::LoadStmt& load, std::uint32_t from, std::vector<Diagnostic>& errors) {
        auto error = [&](std::string message) {
            errors.push_back(Diagnostic{load.loc, std::move(message), from ? files_[from] : std::string()});
            return ast::StmtList{};
        };
        if (!input_.reader) return error("LOAD of .bas files is not available here");
        auto source = input_.reader(load.path, files_[from]);
        if (!source) return error(std::format("cannot LOAD \"{}\": {}", load.path, source.error()));
        if (std::ranges::find(stack_, source->path) != stack_.end()) {
            return error(std::format("LOAD \"{}\" is circular", load.path));
        }
        if (!loaded_.insert(source->path).second) return {};  // load-once
        auto file = static_cast<std::uint32_t>(files_.size());
        files_.push_back(source->path);
        buffers_.push_back(std::make_unique<std::string>(std::move(source->text)));
        auto program = parse_source(*buffers_.back(), file);
        if (!program) {
            for (auto& d : program.error()) {
                d.file = files_[file];
                errors.push_back(std::move(d));
            }
            return {};
        }
        stack_.push_back(files_[file]);
        auto nested = expand(program->body, file);
        stack_.pop_back();
        for (auto& d : nested) errors.push_back(std::move(d));
        return std::move(program->body);
    }

    const CompileInput& input_;
    std::vector<std::string> files_;
    std::vector<std::unique_ptr<std::string>> buffers_;
    std::set<std::string> loaded_;
    std::vector<std::string> stack_;
};

}  // namespace

std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(const CompileInput& input, ir::LowerOptions options) {
    auto program = parse_source(input.source);
    if (!program) return std::unexpected(std::move(program.error()));
    Loader loader(input);
    auto errors = loader.expand(program->body, 0);
    if (!errors.empty()) return std::unexpected(std::move(errors));
    // The loaded sources must outlive lowering (the AST references them).
    auto buffers = loader.buffers();
    std::vector<std::string> files = loader.files();
    ir::Lowerer lowerer(std::move(options));
    auto module = lowerer.lower(*program);
    if (!module) {
        for (auto& d : module.error()) {
            if (d.file.empty() && d.loc.file != 0 && d.loc.file < files.size()) d.file = files[d.loc.file];
        }
        return module;
    }
    module->files = std::move(files);
    return module;
}

std::expected<ir::Module, std::vector<Diagnostic>> compile_to_ir(std::string_view source, ir::LowerOptions options) {
    return compile_to_ir(CompileInput{source, {}, {}}, std::move(options));
}

}  // namespace pasic
