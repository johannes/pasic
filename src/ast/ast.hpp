#pragma once
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace pasic::ast {

struct Statement;
struct Expression;

// AST Node base
struct Node {
    virtual ~Node() = default;
};

struct Expression : public Node {
    virtual ~Expression() = default;
};
using ExpressionPtr = std::unique_ptr<Expression>;

// Minimal Statement stub (will expand to Print, Let, etc.)
struct Statement : public Node {
    // Optional label attached to this statement (if any)
    std::string_view label;
    Statement() = default;
    explicit Statement(std::string_view label_) : label(label_) {}
    virtual ~Statement() = default;
};
using StatementPtr = std::unique_ptr<Statement>;

struct PrintStatement : public Statement {
    std::vector<ExpressionPtr> args;
    PrintStatement(std::vector<ExpressionPtr> a, std::string_view label = {})
        : Statement(label), args(std::move(a)) {}
};

// Label definition (e.g., start:)
struct LabelStatement : public Statement {
    std::string_view label;
    explicit LabelStatement(std::string_view l) : label(l) {}
};

// GOTO statement (e.g., GOTO start)
struct GotoStatement : public Statement {
    std::string_view target_label;
    GotoStatement(std::string_view tgt, std::string_view label = {})
        : Statement(label), target_label(tgt) {}
};

// REM/comment statement
struct RemStatement : public Statement {
    std::string_view comment;
    RemStatement(std::string_view c, std::string_view label = {})
        : Statement(label), comment(c) {}
};

struct Variable {
    std::string_view name;
    std::string_view type_suffix; // e.g., "%", "$", etc.
    Variable(std::string_view n, std::string_view t = {}) : name(n), type_suffix(t) {}
};

struct VariableExpr : public Expression {
    Variable var;
    VariableExpr(const Variable& v) : var(v) {}
};

enum class BinaryOp { Add, Sub, Mul, Div };
struct BinaryExpr : public Expression {
    BinaryOp op;
    ExpressionPtr left;
    ExpressionPtr right;
    BinaryExpr(BinaryOp o, ExpressionPtr l, ExpressionPtr r)
        : op(o), left(std::move(l)), right(std::move(r)) {}
};

// Very simple Expression stub for start/to/step (expand as needed for full BASIC)
struct IntegerLiteral : public Expression {
    int value;
    IntegerLiteral(int v) : value(v) {}
};
struct StringLiteral : public Expression {
    std::string_view value;
    StringLiteral(std::string_view v) : value(v) {}
};

struct ForStatement : public Statement {
    Variable counter;
    ExpressionPtr start, end, step;
    std::vector<StatementPtr> body;
    ForStatement(const Variable& c, ExpressionPtr s, ExpressionPtr e, ExpressionPtr st, std::vector<StatementPtr> b, std::string_view label = {})
        : Statement(label), counter(c), start(std::move(s)), end(std::move(e)), step(std::move(st)), body(std::move(b)) {}
};

struct NextStatement : public Statement {
    Variable counter; // empty if just NEXT
    NextStatement(const Variable& c, std::string_view label = {})
        : Statement(label), counter(c) {}
};

using StatementPtr = std::unique_ptr<Statement>;
using ExpressionPtr = std::unique_ptr<Expression>;

} // namespace pasic::ast
