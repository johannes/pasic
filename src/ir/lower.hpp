#pragma once
// AST -> IR lowering, including the semantic checks needed for it.
//
// This is the first, minimal slice of semantic analysis (DESIGN.md roadmap
// items 9-12): scalar variables typed by suffix, CONST, labels, QuickBASIC
// conversion rules. Statements are lowered through a registry keyed by AST
// node type, so modules that add statement types also add their lowering.
// Anything without a lowering is reported as "not supported by the compiler
// yet" rather than silently miscompiled.

#include <expected>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <vector>

#include "ast/ast.hpp"
#include "common/diagnostic.hpp"
#include "ir/ir.hpp"

namespace pasic::ir {

class Lowerer {
public:
    using StatementFn = std::function<Result<void>(Lowerer&, const ast::Statement&)>;

    Lowerer();

    void register_statement(std::type_index type, StatementFn fn);
    std::expected<Module, std::vector<Diagnostic>> lower(const ast::Program& program);

    // ---- API for statement lowerings ---------------------------------------

    Result<void> statements(const ast::StmtList& body);
    Result<Value> expression(const ast::Expression& e);
    // Converts `v` to `target` following QuickBASIC assignment rules.
    Result<Value> convert(Value v, Type target, SourceLocation loc);
    Result<Value> to_integer(Value v, SourceLocation loc);
    Result<void> branch_if(const ast::Expression& cond, bool when_true, std::uint32_t label);

    // The variable `name` refers to (created on first use).
    Result<Value> variable(const ast::NameExpr& name);
    Value hidden_variable(Type type, std::string_view purpose);
    std::uint32_t label_ref(std::string_view name, SourceLocation loc);
    Result<void> define_label(std::string_view name, SourceLocation loc);

    std::uint32_t new_label() { return fn_.label_count++; }
    void place(std::uint32_t label);
    Value new_temp(Type type) { return Value::temp(fn_.temp_count++, type); }
    void emit(Instr in);
    // Emits `result = op a, b` into a new temp of type `type`.
    Value emit_op(Op op, Type type, Value a, Value b, SourceLocation loc);
    Value emit_call(RuntimeFn fn, Type type, std::vector<Value> args, SourceLocation loc);
    void emit_call_void(RuntimeFn fn, std::vector<Value> args, SourceLocation loc);

    enum class LoopKind { For, Do };
    void push_loop(LoopKind kind, std::uint32_t exit_label) { loops_.push_back({kind, exit_label}); }
    void pop_loop() { loops_.pop_back(); }
    // Exit label of the innermost loop of `kind`, or nullopt.
    std::optional<std::uint32_t> loop_exit(LoopKind kind) const;

    bool is_constant(std::string_view name) const { return constants_.contains(to_upper(name)); }
    Result<void> define_constant(std::string_view name, lexer::Suffix suffix, Value value, SourceLocation loc);

private:
    Result<Value> binary(const ast::BinaryExpr& e);
    Result<Value> unary(const ast::UnaryExpr& e);
    Result<Value> comparison(ast::BinaryOp op, Value a, Value b, SourceLocation loc);

    struct LabelInfo {
        std::uint32_t id;
        bool defined = false;
        SourceLocation first_ref;
        std::string spelling;  // as first written, for diagnostics
    };
    struct Loop {
        LoopKind kind;
        std::uint32_t exit;
    };

    std::unordered_map<std::type_index, StatementFn> lowerings_;
    Function fn_;
    std::map<std::string, std::uint32_t, std::less<>> var_index_;
    std::map<std::string, Value, std::less<>> constants_;
    std::map<std::string, LabelInfo, std::less<>> labels_;
    std::vector<Loop> loops_;
    std::vector<Diagnostic> diagnostics_;
    SourceLocation current_loc_;
};

// The PASIC type a suffix denotes, or an error for unsupported suffixes.
Result<Type> type_of_suffix(lexer::Suffix suffix, SourceLocation loc);

}  // namespace pasic::ir
