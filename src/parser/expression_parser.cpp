#include "expression_parser.hpp"
#include <cctype>
#include <string>
#include <optional>

namespace pasic::parser {

using namespace pasic::ast;

namespace {

// Expression parsing helper with operator precedence
class ExprParser {
public:
    ExprParser(std::string_view sv) : expr(sv), pos(0) {}
    ExpressionPtr parse() { return parse_addsub(); }

private:
    std::string_view expr;
    size_t pos;

    void skip_ws() { while (pos < expr.size() && std::isspace((unsigned char)expr[pos])) ++pos; }

    // <expr> ::= <addsub>
    ExpressionPtr parse_addsub() {
        auto left = parse_muldiv();
        while (true) {
            skip_ws();
            if (match('+')) {
                auto right = parse_muldiv();
                left = std::make_unique<BinaryExpr>(BinaryOp::Add, std::move(left), std::move(right));
            } else if (match('-')) {
                auto right = parse_muldiv();
                left = std::make_unique<BinaryExpr>(BinaryOp::Sub, std::move(left), std::move(right));
            } else {
                break;
            }
        }
        return left;
    }

    // <muldiv> ::= <factor> { ('*' | '/') <factor> }
    ExpressionPtr parse_muldiv() {
        auto left = parse_factor();
        while (true) {
            skip_ws();
            if (match('*')) {
                auto right = parse_factor();
                left = std::make_unique<BinaryExpr>(BinaryOp::Mul, std::move(left), std::move(right));
            } else if (match('/')) {
                auto right = parse_factor();
                left = std::make_unique<BinaryExpr>(BinaryOp::Div, std::move(left), std::move(right));
            } else {
                break;
            }
        }
        return left;
    }

    // <factor> ::= <int> | <ident> | '(' <expr> ')'
    ExpressionPtr parse_factor() {
        skip_ws();
        if (match('(')) {
            auto inner = parse_addsub();
            skip_ws();
            if (!match(')')) return nullptr;
            return inner;
        } else if (std::isdigit(peek())) {
            return parse_int();
        } else if (std::isalpha(peek()) || peek() == '_') {
            return parse_var();
        }
        return nullptr;
    }

    ExpressionPtr parse_int() {
        skip_ws();
        int v = 0, consumed = 0;
        auto start = pos;
        while (pos < expr.size() && std::isdigit(expr[pos])) {
            v = v * 10 + (expr[pos] - '0');
            ++pos;
            ++consumed;
        }
        if (consumed == 0) return nullptr;
        return std::make_unique<IntegerLiteral>(v);
    }

    ExpressionPtr parse_var() {
        skip_ws();
        auto start = pos;
        while (pos < expr.size() &&
                (std::isalnum(expr[pos]) || expr[pos] == '_' || expr[pos] == '%' || expr[pos] == '$' || expr[pos] == '!'))
            ++pos;
        if (start == pos) return nullptr;
        auto var_sv = expr.substr(start, pos - start);
        Variable v = parse_variable(var_sv);
        return std::make_unique<VariableExpr>(v);
    }

    char peek() const { return pos < expr.size() ? expr[pos] : 0; }
    bool match(char c) {
        skip_ws();
        if (pos < expr.size() && expr[pos] == c) { ++pos; return true; }
        return false;
    }
};

// Exposed API
} // anonymous namespace

ExpressionPtr parse_expression(std::string_view expr) {
    ExprParser parser(expr);
    return parser.parse();
}

} // namespace pasic::parser