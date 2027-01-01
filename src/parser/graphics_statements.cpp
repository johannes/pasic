// Graphics statements (designs/GRAPHICS.md), registered after the core ones.
// LINE, VIEW, GET, PUT, and SCREEN keep their core forms (LINE INPUT, VIEW
// PRINT, file GET/PUT, SCREEN mode) and add the graphics ones.

module;

#include "common/macros.hpp"

module pasic.parser;

import std;

import :parser;
import :registry;

namespace pasic::parser {

using namespace pasic::ast;

namespace {

template <class T>
std::unique_ptr<T> make_node(SourceLocation loc) {
    auto node = std::make_unique<T>();
    node->loc = loc;
    return node;
}

// [STEP](x, y)
Result<GraphicsPoint> parse_point(Parser& p, bool allow_step = true) {
    GraphicsPoint pt;
    if (allow_step && p.accept_keyword("STEP")) pt.step = true;
    PASIC_CHECK(p.expect(TokenKind::LParen, "'(' before the coordinates"));
    PASIC_TRY(pt.x, p.parse_expression());
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' between the coordinates"));
    PASIC_TRY(pt.y, p.parse_expression());
    PASIC_CHECK(p.expect(TokenKind::RParen, "')' after the coordinates"));
    return pt;
}

bool at_point(const Parser& p) { return p.check(TokenKind::LParen) || p.check_keyword("STEP"); }

// `[, [a] [, [b] ...]]` after a point: the optional arguments.
Result<ExprList> parse_rest(Parser& p) {
    if (!p.accept(TokenKind::Comma)) return ExprList{};
    return p.parse_optional_args();
}

Result<StmtPtr> parse_pset(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = to_upper(kw.text);
    PASIC_TRY(stmt->first, parse_point(p));
    PASIC_TRY(stmt->args, parse_rest(p));
    if (stmt->args.size() > 1) return p.error_at(p.peek(), std::format("too many arguments for {}", stmt->keyword));
    return stmt;
}

// LINE [[STEP](x1, y1)]-[STEP](x2, y2) [, [colour] [, [B | BF] [, style]]]
Result<StmtPtr> parse_line_graphics(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "LINE";
    if (at_point(p)) {
        PASIC_TRY(stmt->first, parse_point(p));
    }
    PASIC_CHECK(p.expect(TokenKind::Minus, "'-' before the end point"));
    PASIC_TRY(stmt->second, parse_point(p));
    ExprPtr colour, style;
    if (p.accept(TokenKind::Comma)) {
        if (!p.check(TokenKind::Comma) && !p.at_statement_end()) {
            PASIC_TRY(colour, p.parse_expression());
        }
        if (p.accept(TokenKind::Comma)) {
            if (p.check_keyword("B") || p.check_keyword("BF")) {
                stmt->option = to_upper(p.advance().text);
            } else if (!p.check(TokenKind::Comma)) {
                return p.error_at(p.peek(), "expected B or BF");
            }
            if (p.accept(TokenKind::Comma)) {
                PASIC_TRY(style, p.parse_expression());
            }
        }
    }
    stmt->args.push_back(std::move(colour));
    stmt->args.push_back(std::move(style));
    return stmt;
}

// CIRCLE [STEP](x, y), radius [, [colour] [, [start] [, [end] [, aspect]]]]
Result<StmtPtr> parse_circle(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "CIRCLE";
    PASIC_TRY(stmt->first, parse_point(p));
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' before the radius"));
    PASIC_TRY(stmt->args, p.parse_optional_args());
    if (stmt->args.empty() || !stmt->args[0]) return p.error_at(kw, "CIRCLE expects a radius");
    if (stmt->args.size() > 5) return p.error_at(kw, "too many arguments for CIRCLE");
    return stmt;
}

// PAINT [STEP](x, y) [, [paint] [, [border] [, background$]]]
Result<StmtPtr> parse_paint(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "PAINT";
    PASIC_TRY(stmt->first, parse_point(p));
    PASIC_TRY(stmt->args, parse_rest(p));
    if (stmt->args.size() > 3) return p.error_at(kw, "too many arguments for PAINT");
    return stmt;
}

Result<StmtPtr> parse_draw(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "DRAW";
    PASIC_TRY(ExprPtr s, p.parse_expression());
    stmt->args.push_back(std::move(s));
    return stmt;
}

// VIEW [[SCREEN] (x1, y1)-(x2, y2) [, [fill] [, [border]]]]
Result<StmtPtr> parse_view_graphics(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "VIEW";
    if (p.accept_keyword("SCREEN")) stmt->screen = true;
    if (p.at_statement_end() && !stmt->screen) return stmt;
    PASIC_TRY(stmt->first, parse_point(p, false));
    PASIC_CHECK(p.expect(TokenKind::Minus, "'-' between the corners"));
    PASIC_TRY(stmt->second, parse_point(p, false));
    PASIC_TRY(stmt->args, parse_rest(p));
    if (stmt->args.size() > 2) return p.error_at(kw, "too many arguments for VIEW");
    return stmt;
}

// WINDOW [[SCREEN] (x1, y1)-(x2, y2)]
Result<StmtPtr> parse_window(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "WINDOW";
    if (p.accept_keyword("SCREEN")) stmt->screen = true;
    if (p.at_statement_end() && !stmt->screen) return stmt;
    PASIC_TRY(stmt->first, parse_point(p, false));
    PASIC_CHECK(p.expect(TokenKind::Minus, "'-' between the corners"));
    PASIC_TRY(stmt->second, parse_point(p, false));
    return stmt;
}

// PALETTE [attribute, colour] / PALETTE USING array(index)
Result<StmtPtr> parse_palette(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "PALETTE";
    if (p.accept_keyword("USING")) {
        stmt->keyword = "PALETTE USING";
        PASIC_TRY(stmt->array, p.parse_lvalue());
        return stmt;
    }
    if (p.at_statement_end()) return stmt;
    PASIC_TRY(ExprPtr attribute, p.parse_expression());
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' after the attribute"));
    PASIC_TRY(ExprPtr colour, p.parse_expression());
    stmt->args.push_back(std::move(attribute));
    stmt->args.push_back(std::move(colour));
    return stmt;
}

Result<StmtPtr> parse_pcopy(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = "PCOPY";
    PASIC_TRY(ExprPtr source, p.parse_expression());
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' after the source page"));
    PASIC_TRY(ExprPtr destination, p.parse_expression());
    stmt->args.push_back(std::move(source));
    stmt->args.push_back(std::move(destination));
    return stmt;
}

// GET [STEP](x1, y1)-[STEP](x2, y2), array[(index)]
// PUT [STEP](x, y), array[(index)] [, PSET | PRESET | AND | OR | XOR]
Result<StmtPtr> parse_get_put_graphics(Parser& p, const Token& kw) {
    auto stmt = make_node<GraphicsStmt>(kw.loc);
    stmt->keyword = kw.is_keyword("PUT") ? "PUT" : "GET";
    PASIC_TRY(stmt->first, parse_point(p));
    if (stmt->keyword == "GET") {
        PASIC_CHECK(p.expect(TokenKind::Minus, "'-' before the second corner"));
        PASIC_TRY(stmt->second, parse_point(p));
    }
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' before the array"));
    PASIC_TRY(stmt->array, p.parse_lvalue());
    if (stmt->keyword == "PUT" && p.accept(TokenKind::Comma)) {
        for (std::string_view verb : {"PSET", "PRESET", "AND", "OR", "XOR"}) {
            if (p.check_keyword(verb)) {
                p.advance();
                stmt->option = std::string(verb);
                break;
            }
        }
        if (stmt->option.empty()) return p.error_at(p.peek(), "expected PSET, PRESET, AND, OR, or XOR");
    }
    return stmt;
}

// Does a '(' here start a point, (x, y), rather than a parenthesized value?
bool point_ahead(const Parser& p) {
    if (p.check_keyword("STEP")) return true;
    if (!p.check(TokenKind::LParen)) return false;
    int depth = 0;
    for (std::size_t i = 0;; ++i) {
        const Token& t = p.peek(i);
        switch (t.kind) {
            case TokenKind::LParen: ++depth; break;
            case TokenKind::RParen:
                if (--depth == 0) return false;
                break;
            case TokenKind::Comma:
                if (depth == 1) return true;
                break;
            case TokenKind::Newline:
            case TokenKind::Eof:
            case TokenKind::Colon: return false;
            default: break;
        }
    }
}

// IPRINT [[STEP](x, y),] [USING format$;] items — PRINT into the image.
Result<StmtPtr> parse_iprint(Parser& p, const Token& kw) {
    auto stmt = make_node<PrintStmt>(kw.loc);
    stmt->image = true;
    if (point_ahead(p)) {
        PASIC_TRY(stmt->position, parse_point(p));
        if (!p.at_statement_end()) PASIC_CHECK(p.expect(TokenKind::Comma, "',' after the position"));
    }
    if (p.accept_keyword("USING")) {
        PASIC_TRY(stmt->using_format, p.parse_expression());
        PASIC_CHECK(p.expect(TokenKind::Semicolon, "';' after IPRINT USING format"));
    }
    while (!p.at_statement_end()) {
        if (p.accept(TokenKind::Semicolon)) {
            stmt->items.push_back({PrintItem::Kind::Semicolon, nullptr});
        } else if (p.accept(TokenKind::Comma)) {
            stmt->items.push_back({PrintItem::Kind::Comma, nullptr});
        } else {
            PASIC_TRY(ExprPtr e, p.parse_expression());
            stmt->items.push_back({PrintItem::Kind::Expr, std::move(e)});
        }
    }
    return stmt;
}

// A statement whose keyword already has a core form: `graphics` takes over
// when `is_graphics` says so.
void extend(StatementRegistry& r, std::string keyword, std::function<bool(const Parser&)> is_graphics,
            StatementParseFn graphics) {
    const StatementType* core = r.find(keyword);
    StatementParseFn previous = core ? core->parse : StatementParseFn{};
    std::vector<std::string> reserved = core ? core->reserved : std::vector<std::string>{};
    r.add({keyword,
           [previous, is_graphics, graphics](Parser& p, const Token& kw) -> Result<StmtPtr> {
               if (is_graphics(p) || !previous) return graphics(p, kw);
               return previous(p, kw);
           },
           reserved});
}

}  // namespace

void register_graphics_statements(StatementRegistry& r) {
    r.add({"PSET", parse_pset, {}});
    r.add({"PRESET", parse_pset, {}});
    r.add({"CIRCLE", parse_circle, {}});
    r.add({"PAINT", parse_paint, {}});
    r.add({"DRAW", parse_draw, {}});
    r.add({"WINDOW", parse_window, {}});
    r.add({"PALETTE", parse_palette, {}});
    r.add({"PCOPY", parse_pcopy, {}});
    r.add({"IPRINT", parse_iprint, {}});
    extend(r, "LINE", [](const Parser& p) { return !p.check_keyword("INPUT"); }, parse_line_graphics);
    extend(r, "VIEW", [](const Parser& p) { return !p.check_keyword("PRINT"); }, parse_view_graphics);
    extend(r, "GET", [](const Parser& p) { return at_point(p); }, parse_get_put_graphics);
    extend(r, "PUT", [](const Parser& p) { return at_point(p); }, parse_get_put_graphics);
    // SCREEN IMAGE img@
    extend(
        r, "SCREEN",
        [](const Parser& p) {
            return p.check_keyword("IMAGE") && !p.check(TokenKind::Comma, 1) && p.peek(1).kind != TokenKind::Newline &&
                   p.peek(1).kind != TokenKind::Eof && p.peek(1).kind != TokenKind::Colon;
        },
        [](Parser& p, const Token& kw) -> Result<StmtPtr> {
            auto stmt = make_node<GraphicsStmt>(kw.loc);
            stmt->keyword = "SCREEN IMAGE";
            p.advance();  // IMAGE
            PASIC_TRY(ExprPtr image, p.parse_expression());
            stmt->args.push_back(std::move(image));
            return stmt;
        });
}

}  // namespace pasic::parser
