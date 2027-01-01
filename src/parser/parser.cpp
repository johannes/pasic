module;

#include "common/macros.hpp"


module pasic.parser;

import std;

import :parser;

namespace pasic::parser {

using namespace pasic::ast;

namespace {

template <class T>
std::unique_ptr<T> make_node(SourceLocation loc) {
    auto node = std::make_unique<T>();
    node->loc = loc;
    return node;
}

ExprPtr make_binary(BinaryOp op, SourceLocation loc, ExprPtr l, ExprPtr r) {
    auto e = make_node<BinaryExpr>(loc);
    e->op = op;
    e->left = std::move(l);
    e->right = std::move(r);
    return e;
}

// True if `b` follows `a` with no characters in between.
bool adjacent(const Token& a, const Token& b) {
    return a.text.data() + a.text.size() + lexer::suffix_text(a.suffix).size() == b.text.data();
}

}  // namespace

Parser::Parser(std::vector<Token> tokens, const StatementRegistry& registry)
    : tokens_(std::move(tokens)), registry_(registry) {
    if (tokens_.empty() || tokens_.back().kind != TokenKind::Eof) {
        tokens_.push_back(Token{});
    }
}

// ------------------------------------------------------------ token helpers

const Token& Parser::peek(std::size_t ahead) const {
    std::size_t i = pos_ + ahead;
    return i < tokens_.size() ? tokens_[i] : tokens_.back();
}

const Token& Parser::advance() {
    const Token& t = peek();
    if (pos_ < tokens_.size() - 1) ++pos_;
    return t;
}

bool Parser::accept(TokenKind kind) {
    if (!check(kind)) return false;
    advance();
    return true;
}

std::string Parser::describe(const Token& tok) const {
    switch (tok.kind) {
        case TokenKind::Identifier:
            return std::format("'{}{}'", tok.text, lexer::suffix_text(tok.suffix));
        case TokenKind::Integer:
        case TokenKind::Float:
        case TokenKind::String:
            return std::format("{} {}", lexer::token_kind_name(tok.kind), tok.text);
        default:
            return std::string(lexer::token_kind_name(tok.kind));
    }
}

std::unexpected<Diagnostic> Parser::error_at(const Token& tok, std::string message) const {
    return make_error(tok.loc, std::move(message));
}

void Parser::report(const Token& tok, std::string message) { report(tok.loc, std::move(message)); }

void Parser::report(SourceLocation loc, std::string message) {
    diagnostics_.push_back(Diagnostic{loc, std::move(message)});
}

Result<Token> Parser::expect(TokenKind kind, std::string_view what) {
    if (!check(kind)) {
        return error_at(peek(), std::format("expected {}, found {}", what, describe(peek())));
    }
    return advance();
}

bool Parser::check_keyword(std::string_view kw, std::size_t ahead) const {
    return peek(ahead).is_keyword(kw);
}

bool Parser::accept_keyword(std::string_view kw) {
    if (!check_keyword(kw)) return false;
    advance();
    return true;
}

Result<void> Parser::expect_keyword(std::string_view kw) {
    if (!accept_keyword(kw)) {
        return error_at(peek(), std::format("expected {}, found {}", kw, describe(peek())));
    }
    return {};
}

bool Parser::at_statement_end() const {
    switch (peek().kind) {
        case TokenKind::Colon:
        case TokenKind::Newline:
        case TokenKind::Eof:
        case TokenKind::Comment:
            return true;
        default:
            return check_keyword("ELSE");
    }
}

Result<void> Parser::expect_statement_end() {
    if (pending_next_ || at_statement_end()) return {};
    return error_at(peek(), std::format("expected end of statement, found {}", describe(peek())));
}

bool Parser::is_reserved(const Token& tok) const {
    return tok.kind == TokenKind::Identifier && tok.suffix == lexer::Suffix::None &&
           registry_.is_reserved(tok.text);
}

Result<Token> Parser::expect_name(std::string_view what) {
    const Token& t = peek();
    if (t.kind != TokenKind::Identifier) {
        return error_at(t, std::format("expected {}, found {}", what, describe(t)));
    }
    if (is_reserved(t)) {
        return error_at(t, std::format("expected {}, found reserved word {}", what, describe(t)));
    }
    return advance();
}

Result<LabelRef> Parser::parse_label_ref() {
    const Token& t = peek();
    if (t.kind == TokenKind::Integer && t.suffix == lexer::Suffix::None) {
        advance();
        return LabelRef{t.text, t.loc};
    }
    if (t.kind == TokenKind::Identifier && t.suffix == lexer::Suffix::None && !is_reserved(t)) {
        advance();
        return LabelRef{t.text, t.loc};
    }
    return error_at(t, std::format("expected label or line number, found {}", describe(t)));
}

bool Parser::take_pending_next() {
    bool was = pending_next_;
    pending_next_ = false;
    return was;
}

void Parser::recover() {
    // Skip the rest of the current line. A pending NEXT belongs to the
    // failed construct and is dropped.
    pending_next_ = false;
    while (!check(TokenKind::Newline) && !check(TokenKind::Eof)) advance();
    accept(TokenKind::Newline);
}

// -------------------------------------------------------------- statements

std::expected<Program, std::vector<Diagnostic>> Parser::parse_program() {
    Program program;
    auto result = parse_statements({}, {}, {}, /*top_level=*/true);
    if (!result) {
        if (!result.error().reported) diagnostics_.push_back(result.error());
    } else {
        program.body = std::move(result->body);
    }
    if (!diagnostics_.empty()) {
        // Errors from unclosed blocks are found while unwinding, innermost
        // first; report everything in source order.
        std::ranges::stable_sort(diagnostics_, [](const Diagnostic& a, const Diagnostic& b) {
            return a.loc.line != b.loc.line ? a.loc.line < b.loc.line : a.loc.column < b.loc.column;
        });
        return std::unexpected(std::move(diagnostics_));
    }
    return program;
}

Result<BlockResult> Parser::parse_block(std::span<const Terminator> terminators,
                                        std::string_view opener, SourceLocation opener_loc) {
    return parse_statements(terminators, opener, opener_loc, /*top_level=*/false);
}

Result<BlockResult> Parser::parse_statements(std::span<const Terminator> terminators,
                                             std::string_view opener, SourceLocation opener_loc,
                                             bool top_level) {
    BlockResult result;
    if (!top_level) open_blocks_.push_back(terminators);
    struct PopGuard {
        Parser* p;
        bool active;
        ~PopGuard() {
            if (active) p->open_blocks_.pop_back();
        }
    } guard{this, !top_level};

    auto matches = [&](const Terminator& term) {
        return check_keyword(term.first) && (term.second.empty() || check_keyword(term.second, 1));
    };
    // The last terminator is the one that closes the block (END IF, not ELSE).
    auto describe_terms = [](std::span<const Terminator> terms) {
        const Terminator& close = terms.back();
        return close.second.empty() ? std::string(close.first)
                                    : std::format("{} {}", close.first, close.second);
    };

    for (;;) {
        while (accept(TokenKind::Newline) || accept(TokenKind::Colon)) {
        }

        if (pending_next_) {
            for (std::size_t i = 0; i < terminators.size(); ++i) {
                if (iequals(terminators[i].first, "NEXT")) {
                    result.terminator = i;
                    return result;
                }
            }
            diagnostics_.push_back(Diagnostic{pending_next_loc_, "NEXT without FOR"});
            recover();
            continue;
        }

        if (check(TokenKind::Eof)) {
            if (top_level) return result;
            return make_error(opener_loc, std::format("{} without {}", opener, describe_terms(terminators)));
        }

        for (std::size_t i = 0; i < terminators.size(); ++i) {
            if (matches(terminators[i])) {
                result.terminator = i;
                return result;
            }
        }

        // A terminator of an enclosing block means this block was never
        // closed. Report it here and unwind without skipping that line, so
        // the enclosing block still sees its terminator.
        if (!top_level) {
            for (std::size_t b = 0; b + 1 < open_blocks_.size(); ++b) {
                for (const auto& term : open_blocks_[b]) {
                    if (!matches(term)) continue;
                    Diagnostic d{opener_loc, std::format("{} without {}", opener, describe_terms(terminators))};
                    diagnostics_.push_back(d);
                    d.reported = true;
                    return std::unexpected(std::move(d));
                }
            }
        }

        auto stmt = parse_statement();
        if (!stmt) {
            if (stmt.error().reported) continue;  // inner block already reported; resume here
            diagnostics_.push_back(std::move(stmt.error()));
            recover();
            continue;
        }
        bool is_label = dynamic_cast<LabelStmt*>(stmt->get()) != nullptr;
        result.body.push_back(std::move(*stmt));
        if (!is_label) {
            auto end = expect_statement_end();
            if (!end) {
                diagnostics_.push_back(std::move(end.error()));
                recover();
            }
        }
    }
}

Result<StmtList> Parser::parse_inline_statements(bool stop_at_else) {
    StmtList body;
    for (;;) {
        if (check(TokenKind::Newline) || check(TokenKind::Eof) || check(TokenKind::Comment)) break;
        if (stop_at_else && check_keyword("ELSE")) break;
        PASIC_TRY(StmtPtr stmt, parse_statement());
        body.push_back(std::move(stmt));
        if (pending_next_) break;
        if (accept(TokenKind::Colon)) continue;
        PASIC_CHECK(expect_statement_end());
        break;
    }
    return body;
}

Result<StmtPtr> Parser::parse_statement() {
    const Token& tok = peek();

    // Line number label: `100 PRINT "x"`.
    if (tok.kind == TokenKind::Integer && tok.line_start && tok.suffix == lexer::Suffix::None) {
        advance();
        auto label = make_node<LabelStmt>(tok.loc);
        label->name = tok.text;
        label->is_line_number = true;
        return label;
    }

    // Alphanumeric label: `Start:` at the beginning of a line.
    if (tok.kind == TokenKind::Identifier && tok.line_start && tok.suffix == lexer::Suffix::None &&
        check(TokenKind::Colon, 1) && !is_reserved(tok) && !registry_.find(tok.text)) {  // soft keywords: no labels
        advance();
        advance();
        auto label = make_node<LabelStmt>(tok.loc);
        label->name = tok.text;
        return label;
    }

    if (tok.kind == TokenKind::Comment) {
        advance();
        auto rem = make_node<RemStmt>(tok.loc);
        rem->text = tok.body;
        return rem;
    }

    if (tok.kind == TokenKind::Backslash) {
        auto stmt = make_node<PhpCallStmt>(tok.loc);
        PASIC_TRY(stmt->call, parse_php_name());
        return stmt;
    }

    if (tok.kind == TokenKind::DataText || (tok.kind == TokenKind::Identifier && tok.suffix == lexer::Suffix::None)) {
        std::string_view keyword = tok.kind == TokenKind::DataText ? std::string_view("DATA") : tok.text;
        const StatementType* type = registry_.find(keyword);
        if (type && type->soft && tok.kind == TokenKind::Identifier && assignment_follows()) type = nullptr;
        if (type) {
            Token kw = advance();
            PASIC_TRY(StmtPtr stmt, type->parse(*this, kw));
            if (stmt && stmt->loc.line == 0) stmt->loc = kw.loc;
            return stmt;
        }
        if (tok.kind == TokenKind::DataText) {
            return error_at(tok, "DATA statements are not available");
        }
        if (is_reserved(tok)) {
            return error_at(tok, std::format("unexpected {}", describe(tok)));
        }
    }

    if (tok.kind == TokenKind::Identifier) return parse_assignment_or_call();

    return error_at(tok, std::format("expected statement, found {}", describe(tok)));
}

// After a name: `= ...` or `(...) = ...` (an array element or record
// field assignment), for soft keywords such as NAME.
bool Parser::assignment_follows() const {
    std::size_t i = 1;
    if (check(TokenKind::LParen, i)) {
        int depth = 0;
        for (;; ++i) {
            TokenKind k = peek(i).kind;
            if (k == TokenKind::Newline || k == TokenKind::Eof || k == TokenKind::Colon) return false;
            if (k == TokenKind::LParen) ++depth;
            if (k == TokenKind::RParen && --depth == 0) break;
        }
        ++i;
    }
    // name.field = (a dotted name lexes as one identifier)
    return check(TokenKind::Equal, i);
}

Result<StmtPtr> Parser::parse_assignment_or_call() {
    std::size_t start = pos_;
    const Token& name = peek();

    PASIC_TRY(auto target, parse_lvalue());
    if (const Token& eq = peek(); eq.kind == TokenKind::Equal) {
        advance();
        auto stmt = make_node<AssignStmt>(name.loc);
        stmt->target = std::move(target);
        PASIC_TRY(stmt->value, parse_expression());
        return stmt;
    }

    // Not an assignment: an implicit SUB call `Name arg, arg`.
    pos_ = start;
    advance();
    if (name.suffix != lexer::Suffix::None) {
        return error_at(peek(), std::format("expected '=' after {}, found {}", describe(name), describe(peek())));
    }
    auto call = make_node<CallStmt>(name.loc);
    call->name = name.text;
    if (!at_statement_end()) {
        PASIC_TRY(call->args, parse_expression_list());
    }
    return call;
}

// ------------------------------------------------------------- expressions

Result<ExprPtr> Parser::parse_expression() { return parse_imp(); }

Result<ExprList> Parser::parse_expression_list() {
    ExprList list;
    do {
        PASIC_TRY(ExprPtr e, parse_expression());
        list.push_back(std::move(e));
    } while (accept(TokenKind::Comma));
    return list;
}

Result<ExprPtr> Parser::parse_lvalue() {
    PASIC_TRY(Token name, expect_name("variable name"));
    auto e = make_node<NameExpr>(name.loc);
    e->name = name.text;
    e->suffix = name.suffix;
    PASIC_CHECK(parse_call_args(e->has_parens, e->args));
    return parse_members(std::move(e));
}

Result<ExprPtr> Parser::parse_members(ExprPtr base) {
    while (check(TokenKind::Dot)) {
        const Token& dot = advance();
        PASIC_TRY(Token field, expect(TokenKind::Identifier, "field name after '.'"));
        auto m = make_node<MemberExpr>(dot.loc);
        m->base = std::move(base);
        m->field = field.text;
        m->suffix = field.suffix;
        base = std::move(m);
    }
    return base;
}

Result<ExprList> Parser::parse_optional_args() {
    ExprList args;
    if (at_statement_end()) return args;
    for (;;) {
        if (check(TokenKind::Comma)) {
            args.push_back(nullptr);
        } else {
            PASIC_TRY(ExprPtr e, parse_expression());
            args.push_back(std::move(e));
            if (at_statement_end()) break;
        }
        PASIC_CHECK(expect(TokenKind::Comma, "','"));
        if (at_statement_end()) {
            args.push_back(nullptr);
            break;
        }
    }
    return args;
}

Result<void> Parser::parse_call_args(bool& has_parens, ExprList& args, bool file_numbers) {
    if (!accept(TokenKind::LParen)) return {};
    has_parens = true;
    if (accept(TokenKind::RParen)) return {};
    if (file_numbers) {
        // INPUT$(n, #file): '#' may precede an argument.
        do {
            accept(TokenKind::Hash);
            PASIC_TRY(ExprPtr e, parse_expression());
            args.push_back(std::move(e));
        } while (accept(TokenKind::Comma));
        PASIC_CHECK(expect(TokenKind::RParen, "')'"));
        return {};
    }
    PASIC_TRY(args, parse_expression_list());
    PASIC_CHECK(expect(TokenKind::RParen, "')'"));
    return {};
}

#define PASIC_LEFT_ASSOC(fn, next, ...)                                   \
    Result<ExprPtr> Parser::fn() {                                         \
        PASIC_TRY(ExprPtr left, next());                                   \
        for (;;) {                                                         \
            const Token& op_tok = peek();                                  \
            BinaryOp op;                                                   \
            if (!(__VA_ARGS__)) return left;                               \
            advance();                                                     \
            PASIC_TRY(ExprPtr right, next());                              \
            left = make_binary(op, op_tok.loc, std::move(left), std::move(right)); \
        }                                                                  \
    }

PASIC_LEFT_ASSOC(parse_imp, parse_eqv, op_tok.is_keyword("IMP") && ((op = BinaryOp::Imp), true))
PASIC_LEFT_ASSOC(parse_eqv, parse_xor, op_tok.is_keyword("EQV") && ((op = BinaryOp::Eqv), true))
PASIC_LEFT_ASSOC(parse_xor, parse_or, op_tok.is_keyword("XOR") && ((op = BinaryOp::Xor), true))
PASIC_LEFT_ASSOC(parse_or, parse_and, op_tok.is_keyword("OR") && ((op = BinaryOp::Or), true))
PASIC_LEFT_ASSOC(parse_and, parse_not, op_tok.is_keyword("AND") && ((op = BinaryOp::And), true))
PASIC_LEFT_ASSOC(parse_mod, parse_intdiv, op_tok.is_keyword("MOD") && ((op = BinaryOp::Mod), true))
// In operator position `\` is always integer division (DESIGN.md 5.1).
PASIC_LEFT_ASSOC(parse_intdiv, parse_multiplicative,
                 op_tok.kind == TokenKind::Backslash && ((op = BinaryOp::IntDiv), true))
PASIC_LEFT_ASSOC(parse_multiplicative, parse_unary,
                 (op_tok.kind == TokenKind::Star && ((op = BinaryOp::Mul), true)) ||
                     (op_tok.kind == TokenKind::Slash && ((op = BinaryOp::Div), true)))
PASIC_LEFT_ASSOC(parse_additive, parse_mod,
                 (op_tok.kind == TokenKind::Plus && ((op = BinaryOp::Add), true)) ||
                     (op_tok.kind == TokenKind::Minus && ((op = BinaryOp::Sub), true)))

#undef PASIC_LEFT_ASSOC

Result<ExprPtr> Parser::parse_not() {
    if (check_keyword("NOT")) {
        const Token& t = advance();
        auto e = make_node<UnaryExpr>(t.loc);
        e->op = UnaryOp::Not;
        PASIC_TRY(e->operand, parse_not());
        return e;
    }
    return parse_comparison();
}

Result<ExprPtr> Parser::parse_comparison() {
    PASIC_TRY(ExprPtr left, parse_additive());
    for (;;) {
        const Token& t = peek();
        BinaryOp op;
        switch (t.kind) {
            case TokenKind::Equal: op = BinaryOp::Eq; break;
            case TokenKind::NotEqual: op = BinaryOp::Ne; break;
            case TokenKind::Less: op = BinaryOp::Lt; break;
            case TokenKind::LessEqual: op = BinaryOp::Le; break;
            case TokenKind::Greater: op = BinaryOp::Gt; break;
            case TokenKind::GreaterEqual: op = BinaryOp::Ge; break;
            default: return left;
        }
        advance();
        PASIC_TRY(ExprPtr right, parse_additive());
        left = make_binary(op, t.loc, std::move(left), std::move(right));
    }
}

// Unary minus binds looser than `^` (`-2^2` is -4) but tighter than `*`.
Result<ExprPtr> Parser::parse_unary() {
    if (check(TokenKind::Minus) || check(TokenKind::Plus)) {
        const Token& t = advance();
        auto e = make_node<UnaryExpr>(t.loc);
        e->op = t.kind == TokenKind::Minus ? UnaryOp::Negate : UnaryOp::Plus;
        PASIC_TRY(e->operand, parse_unary());
        return e;
    }
    return parse_power();
}

// `^` is left-associative in QuickBASIC: 2^3^2 = 64.
Result<ExprPtr> Parser::parse_power() {
    PASIC_TRY(ExprPtr left, parse_primary());
    while (check(TokenKind::Caret)) {
        const Token& t = advance();
        PASIC_TRY(ExprPtr right, parse_power_operand());
        left = make_binary(BinaryOp::Pow, t.loc, std::move(left), std::move(right));
    }
    return left;
}

// The right operand of `^` may carry its own sign: 2^-1.
Result<ExprPtr> Parser::parse_power_operand() {
    if (check(TokenKind::Minus) || check(TokenKind::Plus)) {
        const Token& t = advance();
        auto e = make_node<UnaryExpr>(t.loc);
        e->op = t.kind == TokenKind::Minus ? UnaryOp::Negate : UnaryOp::Plus;
        PASIC_TRY(e->operand, parse_power_operand());
        return e;
    }
    return parse_primary();
}

Result<ExprPtr> Parser::parse_primary() {
    const Token& t = peek();
    switch (t.kind) {
        case TokenKind::Integer:
        case TokenKind::Float: {
            advance();
            auto e = make_node<NumberLiteral>(t.loc);
            e->is_float = t.kind == TokenKind::Float;
            e->int_value = t.int_value;
            e->float_value = t.float_value;
            e->suffix = t.suffix;
            e->text = t.text;
            return e;
        }
        case TokenKind::String: {
            advance();
            auto e = make_node<StringLiteral>(t.loc);
            e->value = t.body;
            return e;
        }
        case TokenKind::LParen: {
            advance();
            auto e = make_node<ParenExpr>(t.loc);
            PASIC_TRY(e->inner, parse_expression());
            PASIC_CHECK(expect(TokenKind::RParen, "')'"));
            return e;
        }
        case TokenKind::Backslash:
            return parse_php_name();
        case TokenKind::Identifier: {
            // PLAY(n), SEEK(n), METHOD(...) are functions as well as statements.
            bool function_form = (t.is_keyword("PLAY") || t.is_keyword("SEEK") || t.is_keyword("METHOD") || t.is_keyword("SCREEN")) &&
                                 check(TokenKind::LParen, 1);
            if (is_reserved(t) && !function_form) {
                return error_at(t, std::format("expected expression, found reserved word {}", describe(t)));
            }
            advance();
            auto e = make_node<NameExpr>(t.loc);
            e->name = t.text;
            e->suffix = t.suffix;
            PASIC_CHECK(parse_call_args(e->has_parens, e->args, t.suffix == lexer::Suffix::String && iequals(t.text, "INPUT")));
            return parse_members(std::move(e));
        }
        default:
            return error_at(t, std::format("expected expression, found {}", describe(t)));
    }
}

// `\NAME[suffix][(args)]`, with optional namespace parts `\Ns\NAME`, or a
// class constant `\Ns\Class::NAME` (CONST only). No blanks inside.
Result<ExprPtr> Parser::parse_php_name() {
    const Token& slash = advance();  // '\'
    const Token* first = &peek();
    if (first->kind != TokenKind::Identifier || !adjacent(slash, *first)) {
        return error_at(*first, "expected PHP name directly after '\\'");
    }
    advance();
    const Token* last = first;
    while (last->suffix == lexer::Suffix::None && check(TokenKind::Backslash) && adjacent(*last, peek()) &&
           check(TokenKind::Identifier, 1) && adjacent(peek(), peek(1))) {
        advance();
        last = &advance();
    }
    bool member = false;
    if (last->suffix == lexer::Suffix::None && check(TokenKind::Colon) && adjacent(*last, peek()) &&
        check(TokenKind::Colon, 1) && adjacent(peek(), peek(1)) && check(TokenKind::Identifier, 2) &&
        adjacent(peek(1), peek(2))) {
        advance();
        advance();
        last = &advance();
        member = true;
    }
    auto e = make_node<PhpNameExpr>(slash.loc);
    e->name = std::string_view(first->text.data(),
                               static_cast<std::size_t>(last->text.data() + last->text.size() - first->text.data()));
    e->suffix = last->suffix;
    PASIC_CHECK(parse_call_args(e->has_parens, e->args));
    if (member && e->has_parens) {
        return error_at(*last, std::format("\\{}() is a static method; PHP calls take functions only", e->name));
    }
    return e;
}

}  // namespace pasic::parser
