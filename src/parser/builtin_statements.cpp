#include "statement_type.hpp"
#include "../ast/ast.hpp"
#include <iostream>
#include <cctype>
#include <algorithm>
#include <string_view>
#include <vector>
#include <optional>
#include "expression_parser.hpp"

namespace pasic::parser {

// Helpers
static std::string_view ltrim_view(std::string_view sv) {
    size_t i = 0;
    while (i < sv.size() && std::isspace(static_cast<unsigned char>(sv[i]))) ++i;
    sv.remove_prefix(i);
    return sv;
}
/* Variable parsing now handled in expression_parser.hpp */
// Very basic int literal parser (for start/to/step—for real code, needs expression parser)
static pasic::ast::ExpressionPtr parse_int_literal(std::string_view s) {
    int v = 0;
    try {
        v = std::stoi(std::string(ltrim_view(s)));
    } catch (...) {}
    return std::make_unique<pasic::ast::IntegerLiteral>(v);
}

// FOR handler
static ParseResult parse_for(const ParseContext& ctx) {
    std::string_view line = ltrim_view(ctx.line);
    // Recognize "FOR var = start TO end [STEP step]"
    if (line.size() < 4 || !std::equal(line.begin(), line.begin() + 3, "FOR", [](char a, char b) { return std::toupper((unsigned char)a) == b; }))
        return {nullptr, ctx.line};

    line = ltrim_view(line.substr(3));
    // Parse variable name (until '=')
    size_t eq = line.find('=');
    if (eq == std::string_view::npos)
        return {nullptr, ctx.line};
    pasic::ast::Variable counter = parse_variable(line.substr(0, eq));
    line = ltrim_view(line.substr(eq + 1));
    // Parse start expr (until TO)
    size_t topos = line.find("TO");
    if (topos == std::string_view::npos)
        return {nullptr, ctx.line};
    pasic::ast::ExpressionPtr start = parse_int_literal(line.substr(0, topos));
    line = ltrim_view(line.substr(topos + 2));
    // Parse end expr (until optional STEP)
    size_t steppos = line.find("STEP");
    pasic::ast::ExpressionPtr end;
    pasic::ast::ExpressionPtr step;
    if (steppos == std::string_view::npos) {
        end = parse_int_literal(line);
        step = std::make_unique<pasic::ast::IntegerLiteral>(1); // default step
        line = {};
    } else {
        end = parse_int_literal(line.substr(0, steppos));
        line = ltrim_view(line.substr(steppos + 4));
        step = parse_int_literal(line);
        line = {};
    }

    // At this point, body parsing must be handled at block level (main parser integration),
    // for testing just parse empty body—fully correct block body and nested parsing requires integration at the parse_program level.
    // So this will only parse "FOR ... = ... TO ... [STEP ...]" as an incomplete stub.

    auto stub_body = std::vector<pasic::ast::StatementPtr>{};
    return {std::make_unique<pasic::ast::ForStatement>(counter, std::move(start), std::move(end), std::move(step), std::move(stub_body)), std::string_view()};
}

// Debug print for FOR
static void debug_print_for(const pasic::ast::Statement* stmt) {
    auto* fs = dynamic_cast<const pasic::ast::ForStatement*>(stmt);
    if (fs) {
        std::cout << "[PARSED] FOR loop, counter: " << fs->counter.name << fs->counter.type_suffix;
        // Print start, end, step
        auto print_expr = [](const pasic::ast::Expression* e) {
            if (!e) std::cout << " ?";
            else if (auto* il = dynamic_cast<const pasic::ast::IntegerLiteral*>(e))
                std::cout << " " << il->value;
            else if (auto* sl = dynamic_cast<const pasic::ast::StringLiteral*>(e))
                std::cout << " \"" << sl->value << "\"";
            else
                std::cout << " ...";
        };
        std::cout << ", start:";
        print_expr(fs->start.get());
        std::cout << ", end:";
        print_expr(fs->end.get());
        std::cout << ", step:";
        print_expr(fs->step.get());
        std::cout << std::endl;
    }
}

// Minimal NEXT handler
static ParseResult parse_next(const ParseContext& ctx) {
    std::string_view line = ltrim_view(ctx.line);
    if (line.size() >= 4 &&
        std::equal(line.begin(), line.begin() + 4, "NEXT", [](char a, char b) { return std::toupper((unsigned char)a) == b; })) {
        // parse var after NEXT (optional)
        line = ltrim_view(line.substr(4));
        pasic::ast::Variable var = parse_variable(line);
        return {std::make_unique<pasic::ast::NextStatement>(var), std::string_view()};
    }
    return {nullptr, ctx.line};
}
static void debug_print_next(const pasic::ast::Statement* stmt) {
    auto* ns = dynamic_cast<const pasic::ast::NextStatement*>(stmt);
    if (ns) {
        std::cout << "[PARSED] NEXT";
        if (!ns->counter.name.empty()) std::cout << " " << ns->counter.name << ns->counter.type_suffix;
        std::cout << std::endl;
    }
}

// (Other parsers...)
static ParseResult parse_label(const ParseContext& ctx) {
    std::string_view line = ltrim_view(ctx.line);
    if (!line.empty() && line.find(':') != std::string_view::npos) {
        size_t colon = line.find(':');
        std::string_view label = line.substr(0, colon);
        while (!label.empty() && std::isspace(static_cast<unsigned char>(label.back())))
            label = label.substr(0, label.size() - 1);
        std::string_view rest = line.substr(colon + 1);
        return {std::make_unique<pasic::ast::LabelStatement>(label), rest};
    }
    return {nullptr, ctx.line};
}
static void debug_print_label(const pasic::ast::Statement* stmt) {
    auto* ls = dynamic_cast<const pasic::ast::LabelStatement*>(stmt);
    if (ls) {
        std::cout << "[PARSED] LABEL: " << ls->label << std::endl;
    }
}

static ParseResult parse_print(const ParseContext& ctx) {
    std::string_view line = ltrim_view(ctx.line);
    if (line.size() >= 5 &&
        std::equal(line.begin(), line.begin() + 5, "PRINT", [](char a, char b) { return std::toupper((unsigned char)a) == b; })) {
        std::string_view rest = line.substr(5);
        rest = ltrim_view(rest);
        // Split by commas only (each can be a full expression)
        std::vector<pasic::ast::ExpressionPtr> args;
        size_t pos = 0;
        while (pos < rest.size()) {
            size_t next_comma = rest.find(',', pos);
            std::string_view arg = (next_comma == std::string_view::npos)
                ? rest.substr(pos)
                : rest.substr(pos, next_comma - pos);
            arg = ltrim_view(arg);
            if (!arg.empty()) {
                auto expr = parse_expression(arg);
                if (expr) args.push_back(std::move(expr));
            }
            if (next_comma == std::string_view::npos) break;
            pos = next_comma + 1;
        }
        return {std::make_unique<pasic::ast::PrintStatement>(std::move(args)), std::string_view()};
    }
    return {nullptr, ctx.line};
}

static void print_expr(const pasic::ast::Expression* e, int depth=0) {
    if (!e) return;
    using namespace pasic::ast;
    if (auto* il = dynamic_cast<const IntegerLiteral*>(e))
        std::cout << il->value;
    else if (auto* ve = dynamic_cast<const VariableExpr*>(e))
        std::cout << ve->var.name << ve->var.type_suffix;
    else if (auto* bin = dynamic_cast<const BinaryExpr*>(e)) {
        std::cout << "(";
        print_expr(bin->left.get());
        switch (bin->op) {
            case BinaryOp::Add: std::cout << " + "; break;
            case BinaryOp::Sub: std::cout << " - "; break;
            case BinaryOp::Mul: std::cout << " * "; break;
            case BinaryOp::Div: std::cout << " / "; break;
        }
        print_expr(bin->right.get());
        std::cout << ")";
    }
    // Could expand for StringLiteral, CallExpr...
}

static void debug_print_print(const pasic::ast::Statement* stmt) {
    auto* ps = dynamic_cast<const pasic::ast::PrintStatement*>(stmt);
    if (ps) {
        std::cout << "[PARSED] PRINT ";
        for (size_t i = 0; i < ps->args.size(); ++i) {
            print_expr(ps->args[i].get());
            if (i + 1 < ps->args.size()) std::cout << ", ";
        }
        std::cout << std::endl;
    }
}

static ParseResult parse_goto(const ParseContext& ctx) {
    std::string_view line = ltrim_view(ctx.line);
    if (line.size() >= 4 &&
        std::equal(line.begin(), line.begin() + 4, "GOTO", [](char a, char b) { return std::toupper((unsigned char)a) == b; })) {
        std::string_view rest = line.substr(4);
        rest = ltrim_view(rest);
        return {std::make_unique<pasic::ast::GotoStatement>(rest), std::string_view()};
    }
    return {nullptr, ctx.line};
}
static void debug_print_goto(const pasic::ast::Statement* stmt) {
    auto* gs = dynamic_cast<const pasic::ast::GotoStatement*>(stmt);
    if (gs) {
        std::cout << "[PARSED] GOTO statement: target = " << gs->target_label << "\n";
    }
}

void register_builtin_statements() {
    static bool already = false;
    if (already) return;
    already = true;

    StatementType for_type {
        .name = "FOR",
        .parse = parse_for,
        .debug_print = debug_print_for
    };
    StatementType next_type {
        .name = "NEXT",
        .parse = parse_next,
        .debug_print = debug_print_next
    };
    StatementType print_type {
        .name = "PRINT",
        .parse = parse_print,
        .debug_print = debug_print_print
    };
    StatementType goto_type {
        .name = "GOTO",
        .parse = parse_goto,
        .debug_print = debug_print_goto
    };
    StatementType label_type {
        .name = "LABEL",
        .parse = parse_label,
        .debug_print = debug_print_label
    };

    auto& registry = StatementRegistry::instance();
    registry.register_type(for_type);
    registry.register_type(next_type);
    registry.register_type(print_type);
    registry.register_type(goto_type);
    registry.register_type(label_type);
}

} // namespace pasic::parser