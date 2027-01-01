// V1 core statements (DESIGN.md section 14.1), registered through the
// statement registry like any extension would be.

module;

#include "common/macros.hpp"


module pasic.parser;

import std;

import :parser;
import :registry;

namespace pasic::parser {

using namespace pasic::ast;
using lexer::Suffix;

namespace {

template <class T>
std::unique_ptr<T> make_node(SourceLocation loc) {
    auto node = std::make_unique<T>();
    node->loc = loc;
    return node;
}

// ---------------------------------------------------------------- helpers

// `#n,` before the items of PRINT, WRITE, INPUT, LINE INPUT; null if absent.
Result<ExprPtr> parse_file_prefix(Parser& p) {
    if (!p.accept(TokenKind::Hash)) return ExprPtr{};
    PASIC_TRY(ExprPtr number, p.parse_expression());
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' after file number"));
    return number;
}

// `[#]n` in OPEN, CLOSE, FIELD, GET, PUT.
Result<ExprPtr> parse_file_number(Parser& p) {
    p.accept(TokenKind::Hash);
    return p.parse_expression();
}

Result<void> reject_as_clause(Parser& p) {
    if (p.check_keyword("AS")) {
        return p.error_at(p.peek(), "AS is not allowed here; declare the type with DIM");
    }
    return {};
}

// `AS INTEGER`, `AS STRING * 20`, `AS TypeName` (after AS).
Result<TypeRef> parse_type_ref(Parser& p) {
    PASIC_TRY(Token name, p.expect(TokenKind::Identifier, "type name"));
    TypeRef ref{name.text, 0, name.loc};
    if (name.suffix != Suffix::None) return p.error_at(name, "type names cannot have a suffix");
    if (name.is_keyword("STRING") && p.accept(TokenKind::Star)) {
        PASIC_TRY(Token len, p.expect(TokenKind::Integer, "string length after '*'"));
        if (len.int_value < 1 || len.int_value > 32767) return p.error_at(len, "string length must be 1 to 32767");
        ref.string_length = len.int_value;
    }
    return ref;
}

// `name[suffix][()]`
Result<VarRef> parse_var_ref(Parser& p) {
    PASIC_TRY(Token name, p.expect_name("variable name"));
    VarRef ref{name.text, name.suffix, false};
    if (p.accept(TokenKind::LParen)) {
        PASIC_CHECK(p.expect(TokenKind::RParen, "')'"));
        ref.is_array = true;
    }
    return ref;
}

Result<std::vector<Param>> parse_params(Parser& p) {
    std::vector<Param> params;
    if (!p.accept(TokenKind::LParen)) return params;
    if (p.accept(TokenKind::RParen)) return params;
    do {
        if (p.check_keyword("BYVAL")) {
            p.report(p.advance(), "BYVAL is not supported; parenthesize the argument at the call site to pass by value");
        }
        PASIC_TRY(VarRef ref, parse_var_ref(p));
        Param param{ref.name, ref.suffix, ref.is_array, std::nullopt};
        if (p.accept_keyword("AS")) {
            PASIC_TRY(param.as_type, parse_type_ref(p));
        }
        params.push_back(std::move(param));
    } while (p.accept(TokenKind::Comma));
    PASIC_CHECK(p.expect(TokenKind::RParen, "')'"));
    return params;
}

Result<ExprList> parse_lvalue_list(Parser& p) {
    ExprList targets;
    do {
        PASIC_TRY(auto target, p.parse_lvalue());
        targets.push_back(std::move(target));
    } while (p.accept(TokenKind::Comma));
    return targets;
}

Result<void> consume_terminator(Parser& p, const Terminator& t) {
    PASIC_CHECK(p.expect_keyword(t.first));
    if (!t.second.empty()) PASIC_CHECK(p.expect_keyword(t.second));
    return {};
}

// --------------------------------------------------------- simple statements

Result<StmtPtr> parse_let(Parser& p, const Token& kw) {
    auto stmt = make_node<AssignStmt>(kw.loc);
    stmt->explicit_let = true;
    PASIC_TRY(stmt->target, p.parse_lvalue());
    PASIC_CHECK(p.expect(TokenKind::Equal, "'='"));
    PASIC_TRY(stmt->value, p.parse_expression());
    return stmt;
}

Result<StmtPtr> parse_print_common(Parser& p, const Token& kw, bool printer) {
    auto stmt = make_node<PrintStmt>(kw.loc);
    stmt->printer = printer;
    if (!printer) {
        PASIC_TRY(stmt->file, parse_file_prefix(p));
    }
    if (p.accept_keyword("USING")) {
        PASIC_TRY(stmt->using_format, p.parse_expression());
        PASIC_CHECK(p.expect(TokenKind::Semicolon, "';' after PRINT USING format"));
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

Result<StmtPtr> parse_print(Parser& p, const Token& kw) { return parse_print_common(p, kw, false); }
Result<StmtPtr> parse_lprint(Parser& p, const Token& kw) { return parse_print_common(p, kw, true); }

Result<StmtPtr> parse_write(Parser& p, const Token& kw) {
    auto stmt = make_node<WriteStmt>(kw.loc);
    PASIC_TRY(stmt->file, parse_file_prefix(p));
    if (!p.at_statement_end()) {
        PASIC_TRY(stmt->values, p.parse_expression_list());
    }
    return stmt;
}

// INPUT [;] ["prompt" {;|,}] var, ...   /   LINE INPUT [;] ["prompt";] var$
Result<StmtPtr> parse_input_common(Parser& p, const Token& kw, bool line_input) {
    auto stmt = make_node<InputStmt>(kw.loc);
    stmt->line_input = line_input;
    PASIC_TRY(stmt->file, parse_file_prefix(p));
    if (!stmt->file && p.accept(TokenKind::Semicolon)) stmt->keep_cursor = true;
    if (!stmt->file && p.check(TokenKind::String)) {
        Token prompt = p.advance();
        stmt->prompt = prompt.body;
        if (p.accept(TokenKind::Comma)) {
            stmt->question_mark = false;
        } else {
            PASIC_CHECK(p.expect(TokenKind::Semicolon, "';' or ',' after INPUT prompt"));
        }
    }
    PASIC_TRY(stmt->targets, parse_lvalue_list(p));
    if (line_input && stmt->targets.size() != 1) {
        p.report(kw, "LINE INPUT takes exactly one string variable");
    }
    return stmt;
}

Result<StmtPtr> parse_input(Parser& p, const Token& kw) { return parse_input_common(p, kw, false); }

// LINE INPUT; graphics LINE is in graphics_statements.cpp.
Result<StmtPtr> parse_line(Parser& p, const Token& kw) {
    PASIC_CHECK(p.expect_keyword("INPUT"));
    return parse_input_common(p, kw, true);
}

Result<StmtPtr> parse_end(Parser& p, const Token& kw) {
    for (std::string_view block : {"IF", "SELECT", "SUB", "FUNCTION", "TYPE"}) {
        if (p.check_keyword(block)) {
            return p.error_at(kw, std::format("END {} without {}", block, block == "SELECT" ? "SELECT CASE" : block));
        }
    }
    auto stmt = make_node<EndStmt>(kw.loc);
    stmt->kind = EndStmt::Kind::End;
    return stmt;
}

Result<StmtPtr> parse_stop(Parser&, const Token& kw) {
    auto stmt = make_node<EndStmt>(kw.loc);
    stmt->kind = EndStmt::Kind::Stop;
    return stmt;
}

Result<StmtPtr> parse_system(Parser&, const Token& kw) {
    auto stmt = make_node<EndStmt>(kw.loc);
    stmt->kind = EndStmt::Kind::System;
    return stmt;
}

Result<StmtPtr> parse_goto(Parser& p, const Token& kw) {
    auto stmt = make_node<GotoStmt>(kw.loc);
    PASIC_TRY(stmt->target, p.parse_label_ref());
    return stmt;
}

Result<StmtPtr> parse_gosub(Parser& p, const Token& kw) {
    auto stmt = make_node<GotoStmt>(kw.loc);
    stmt->gosub = true;
    PASIC_TRY(stmt->target, p.parse_label_ref());
    return stmt;
}

Result<StmtPtr> parse_return(Parser& p, const Token& kw) {
    auto stmt = make_node<ReturnStmt>(kw.loc);
    if (!p.at_statement_end()) {
        PASIC_TRY(stmt->target, p.parse_label_ref());
    }
    return stmt;
}

// ON ERROR GOTO label | ON ERROR GOTO 0 | ON expr GOTO|GOSUB label, ...
Result<StmtPtr> parse_on(Parser& p, const Token& kw) {
    bool local = p.check_keyword("LOCAL") && p.check_keyword("ERROR", 1);
    if (local) p.advance();
    if (p.accept_keyword("ERROR")) {
        auto stmt = make_node<OnErrorStmt>(kw.loc);
        stmt->local = local;
        if (p.accept_keyword("RESUME")) {
            PASIC_CHECK(p.expect_keyword("NEXT"));
            stmt->resume_next = true;
            return stmt;
        }
        if (p.check_keyword("GOSUB")) {
            return p.error_at(p.peek(), "ON ERROR GOSUB does not exist in QuickBASIC; use ON ERROR GOTO with RESUME");
        }
        PASIC_CHECK(p.expect_keyword("GOTO"));
        if (p.check(TokenKind::Integer) && p.peek().int_value == 0) {
            p.advance();
            return stmt;
        }
        PASIC_TRY(stmt->handler, p.parse_label_ref());
        return stmt;
    }
    for (std::string_view event : {"TIMER", "KEY", "PLAY", "PEN", "STRIG", "COM", "UEVENT"}) {
        if (p.check_keyword(event) && (p.check(TokenKind::LParen, 1) || p.check_keyword("GOSUB", 1))) {
            return p.error_at(p.peek(), std::format("ON {} event trapping is not supported in PASIC", event));
        }
    }
    auto stmt = make_node<OnGotoStmt>(kw.loc);
    PASIC_TRY(stmt->selector, p.parse_expression());
    if (p.accept_keyword("GOSUB")) {
        stmt->gosub = true;
    } else {
        PASIC_CHECK(p.expect_keyword("GOTO"));
    }
    do {
        PASIC_TRY(LabelRef target, p.parse_label_ref());
        stmt->targets.push_back(target);
    } while (p.accept(TokenKind::Comma));
    return stmt;
}

Result<StmtPtr> parse_resume(Parser& p, const Token& kw) {
    auto stmt = make_node<ResumeStmt>(kw.loc);
    if (p.accept_keyword("NEXT")) {
        stmt->kind = ResumeStmt::Kind::Next;
    } else if (p.check(TokenKind::Integer) && p.peek().int_value == 0) {
        p.advance();  // RESUME 0 is RESUME
    } else if (!p.at_statement_end()) {
        stmt->kind = ResumeStmt::Kind::Label;
        PASIC_TRY(stmt->target, p.parse_label_ref());
    }
    return stmt;
}

Result<StmtPtr> parse_error(Parser& p, const Token& kw) {
    auto stmt = make_node<ErrorStmt>(kw.loc);
    PASIC_TRY(stmt->code, p.parse_expression());
    return stmt;
}

Result<StmtPtr> parse_randomize(Parser& p, const Token& kw) {
    auto stmt = make_node<RandomizeStmt>(kw.loc);
    if (!p.at_statement_end()) {
        PASIC_TRY(stmt->seed, p.parse_expression());
    }
    return stmt;
}

Result<StmtPtr> parse_load(Parser& p, const Token& kw) {
    PASIC_TRY(Token path, p.expect(TokenKind::String, "file name string after LOAD"));
    auto stmt = make_node<LoadStmt>(kw.loc);
    stmt->path = path.body;
    return stmt;
}

Result<StmtPtr> parse_swap(Parser& p, const Token& kw) {
    auto stmt = make_node<SwapStmt>(kw.loc);
    PASIC_TRY(stmt->first, p.parse_lvalue());
    PASIC_CHECK(p.expect(TokenKind::Comma, "','"));
    PASIC_TRY(stmt->second, p.parse_lvalue());
    return stmt;
}

Result<StmtPtr> parse_call(Parser& p, const Token& kw) {
    PASIC_TRY(Token name, p.expect_name("SUB name"));
    if (name.suffix != Suffix::None) p.report(name, "SUB names cannot have a type suffix");
    auto stmt = make_node<CallStmt>(kw.loc);
    stmt->name = name.text;
    stmt->explicit_call = true;
    if (p.accept(TokenKind::LParen)) {
        if (!p.check(TokenKind::RParen)) {
            PASIC_TRY(stmt->args, p.parse_expression_list());
        }
        PASIC_CHECK(p.expect(TokenKind::RParen, "')'"));
    }
    return stmt;
}

// ------------------------------------------------------------------- data

Result<StmtPtr> parse_data(Parser& p, const Token& kw) {
    auto stmt = make_node<DataStmt>(kw.loc);
    std::string_view body = kw.body;
    std::size_t i = 0;
    auto skip_blanks = [&] {
        while (i < body.size() && (body[i] == ' ' || body[i] == '\t')) ++i;
    };
    if (body.empty()) return stmt;
    for (;;) {
        skip_blanks();
        DataItem item;
        if (i < body.size() && body[i] == '"') {
            std::size_t close = body.find('"', i + 1);
            if (close == std::string_view::npos) {
                return p.error_at(kw, "unterminated string in DATA");
            }
            item.text = body.substr(i + 1, close - i - 1);
            item.quoted = true;
            i = close + 1;
            skip_blanks();
            if (i < body.size() && body[i] != ',') {
                return p.error_at(kw, "expected ',' after quoted DATA item");
            }
        } else {
            std::size_t comma = body.find(',', i);
            std::string_view raw = body.substr(i, comma == std::string_view::npos ? std::string_view::npos : comma - i);
            std::size_t trim = raw.find_last_not_of(" \t");
            item.text = trim == std::string_view::npos ? std::string_view{} : raw.substr(0, trim + 1);
            i = comma == std::string_view::npos ? body.size() : comma;
        }
        stmt->items.push_back(item);
        if (i >= body.size()) break;
        ++i;  // ','
    }
    return stmt;
}

Result<StmtPtr> parse_read(Parser& p, const Token& kw) {
    auto stmt = make_node<ReadStmt>(kw.loc);
    PASIC_TRY(stmt->targets, parse_lvalue_list(p));
    return stmt;
}

Result<StmtPtr> parse_restore(Parser& p, const Token& kw) {
    auto stmt = make_node<RestoreStmt>(kw.loc);
    if (!p.at_statement_end()) {
        PASIC_TRY(stmt->target, p.parse_label_ref());
    }
    return stmt;
}

// ---------------------------------------------------------- declarations

Result<StmtPtr> parse_const(Parser& p, const Token& kw) {
    auto stmt = make_node<ConstStmt>(kw.loc);
    do {
        PASIC_TRY(Token name, p.expect_name("constant name"));
        PASIC_CHECK(p.expect(TokenKind::Equal, "'='"));
        PASIC_TRY(ExprPtr value, p.parse_expression());
        stmt->defs.push_back(ConstDef{name.text, name.suffix, std::move(value)});
    } while (p.accept(TokenKind::Comma));
    return stmt;
}

Result<StmtPtr> parse_dim(Parser& p, const Token& kw) {
    auto stmt = make_node<DimStmt>(kw.loc);
    stmt->redim = kw.is_keyword("REDIM");
    stmt->preserve = stmt->redim && p.accept_keyword("PRESERVE");
    stmt->shared = p.accept_keyword("SHARED");
    do {
        PASIC_TRY(Token name, p.expect_name("variable name"));
        DimVar var{name.text, name.suffix, false, {}, std::nullopt};
        if (p.accept(TokenKind::LParen)) {
            var.is_array = true;
            do {
                DimBound bound;
                PASIC_TRY(bound.upper, p.parse_expression());
                if (p.accept_keyword("TO")) {
                    bound.lower = std::move(bound.upper);
                    PASIC_TRY(bound.upper, p.parse_expression());
                }
                var.bounds.push_back(std::move(bound));
            } while (p.accept(TokenKind::Comma));
            PASIC_CHECK(p.expect(TokenKind::RParen, "')'"));
        }
        if (stmt->redim && !var.is_array) return p.error_at(name, "REDIM requires an array");
        if (p.accept_keyword("AS")) {
            PASIC_TRY(var.as_type, parse_type_ref(p));
        }
        stmt->vars.push_back(std::move(var));
    } while (p.accept(TokenKind::Comma));
    return stmt;
}

Result<StmtPtr> parse_scope(Parser& p, const Token& kw, ScopeStmt::Kind kind) {
    auto stmt = make_node<ScopeStmt>(kw.loc);
    stmt->kind = kind;
    do {
        PASIC_TRY(VarRef ref, parse_var_ref(p));
        PASIC_CHECK(reject_as_clause(p));
        stmt->vars.push_back(ref);
    } while (p.accept(TokenKind::Comma));
    return stmt;
}

Result<StmtPtr> parse_shared(Parser& p, const Token& kw) { return parse_scope(p, kw, ScopeStmt::Kind::Shared); }
Result<StmtPtr> parse_static(Parser& p, const Token& kw) { return parse_scope(p, kw, ScopeStmt::Kind::Static); }

Result<StmtPtr> parse_option(Parser& p, const Token& kw) {
    if (p.accept_keyword("TYPES")) {
        auto stmt = make_node<OptionTypesStmt>(kw.loc);
        if (p.accept_keyword("QB")) {
            stmt->qb = true;
        } else if (!p.accept_keyword("PHP")) {
            return p.error_at(p.peek(), std::format("expected QB or PHP after OPTION TYPES, found {}", p.describe(p.peek())));
        }
        return stmt;
    }
    PASIC_CHECK(p.expect_keyword("BASE"));
    PASIC_TRY(Token t, p.expect(TokenKind::Integer, "0 or 1 after OPTION BASE"));
    if (t.int_value != 0 && t.int_value != 1) p.report(t, "OPTION BASE must be 0 or 1");
    auto stmt = make_node<OptionBaseStmt>(kw.loc);
    stmt->base = static_cast<int>(t.int_value);
    return stmt;
}

Result<StmtPtr> parse_deftype(Parser& p, const Token& kw) {
    auto stmt = make_node<DefTypeStmt>(kw.loc);
    stmt->keyword = kw.text;
    auto letter = [&]() -> Result<char> {
        const Token& t = p.peek();
        if (t.kind != TokenKind::Identifier || t.text.size() != 1 || t.suffix != Suffix::None) {
            return p.error_at(t, std::format("expected letter, found {}", p.describe(t)));
        }
        p.advance();
        char c = t.text[0];
        return static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    };
    do {
        PASIC_TRY(char from, letter());
        char to = from;
        if (p.accept(TokenKind::Minus)) {
            PASIC_TRY(to, letter());
            if (to < from) p.report(kw, std::format("invalid letter range {}-{}", from, to));
        }
        stmt->ranges.emplace_back(from, to);
    } while (p.accept(TokenKind::Comma));
    return stmt;
}

Result<StmtPtr> parse_declare(Parser& p, const Token& kw) {
    auto stmt = make_node<DeclareStmt>(kw.loc);
    if (p.accept_keyword("FUNCTION")) {
        stmt->is_function = true;
    } else {
        PASIC_CHECK(p.expect_keyword("SUB"));
    }
    PASIC_TRY(Token name, p.expect_name(stmt->is_function ? "FUNCTION name" : "SUB name"));
    if (!stmt->is_function && name.suffix != Suffix::None) {
        p.report(name, "SUB names cannot have a type suffix");
    }
    stmt->name = name.text;
    stmt->suffix = name.suffix;
    if (p.check_keyword("CDECL") || p.check_keyword("ALIAS")) {
        return p.error_at(p.peek(), "DECLARE for non-BASIC procedures is not supported; call PHP functions with '\\'");
    }
    PASIC_TRY(stmt->params, parse_params(p));
    return stmt;
}

// TYPE name / field AS type ... / END TYPE
Result<StmtPtr> parse_type(Parser& p, const Token& kw) {
    if (p.procedure_depth() > 0) p.report(kw, "TYPE definitions must be at module level");
    auto stmt = make_node<TypeStmt>(kw.loc);
    PASIC_TRY(Token name, p.expect_name("type name"));
    if (name.suffix != Suffix::None) p.report(name, "type names cannot have a suffix");
    stmt->name = name.text;
    PASIC_CHECK(p.expect_statement_end());
    for (;;) {
        while (p.accept(TokenKind::Newline) || p.accept(TokenKind::Colon) || p.accept(TokenKind::Comment)) {
        }
        if (p.check(TokenKind::Eof)) return p.error_at(kw, "TYPE without END TYPE");
        if (p.check_keyword("END") && p.check_keyword("TYPE", 1)) {
            p.advance();
            p.advance();
            break;
        }
        PASIC_TRY(Token field, p.expect(TokenKind::Identifier, "field name or END TYPE"));
        if (field.suffix != Suffix::None) {
            return p.error_at(field, "record field names cannot have a suffix; use AS");
        }
        PASIC_CHECK(p.expect_keyword("AS"));
        PASIC_TRY(TypeRef type, parse_type_ref(p));
        stmt->fields.push_back(TypeField{field.text, type, field.loc});
        if (!p.at_statement_end()) {
            return p.error_at(p.peek(), std::format("expected end of line, found {}", p.describe(p.peek())));
        }
    }
    if (stmt->fields.empty()) p.report(kw, "TYPE has no fields");
    return stmt;
}

// ------------------------------------------------------------ files

Result<StmtPtr> parse_open(Parser& p, const Token& kw) {
    auto stmt = make_node<OpenStmt>(kw.loc);
    PASIC_TRY(stmt->path, p.parse_expression());
    if (p.accept_keyword("FOR")) {
        static constexpr std::pair<std::string_view, OpenStmt::Mode> modes[] = {
            {"INPUT", OpenStmt::Mode::Input},   {"OUTPUT", OpenStmt::Mode::Output},
            {"APPEND", OpenStmt::Mode::Append}, {"RANDOM", OpenStmt::Mode::Random},
            {"BINARY", OpenStmt::Mode::Binary}};
        bool found = false;
        for (const auto& [word, mode] : modes) {
            if (p.accept_keyword(word)) {
                stmt->mode = mode;
                found = true;
                break;
            }
        }
        if (!found) {
            return p.error_at(p.peek(), std::format("expected INPUT, OUTPUT, APPEND, RANDOM, or BINARY, found {}",
                                                    p.describe(p.peek())));
        }
    } else if (p.check(TokenKind::Comma)) {
        return p.error_at(p.peek(), "the OPEN mode$, #n, file$ form is not supported; use OPEN file$ FOR mode AS #n");
    }
    // [ACCESS READ | WRITE | READ WRITE] [SHARED | LOCK READ | WRITE | READ WRITE]
    auto read_write = [&](std::string_view what) -> Result<int> {
        if (p.accept_keyword("READ")) return p.accept_keyword("WRITE") ? 3 : 1;
        if (p.accept_keyword("WRITE")) return 2;
        return p.error_at(p.peek(), std::format("expected READ or WRITE after {}, found {}", what, p.describe(p.peek())));
    };
    if (p.accept_keyword("ACCESS")) {
        PASIC_TRY(int a, read_write("ACCESS"));
        stmt->access = static_cast<OpenStmt::Access>(a);
    }
    if (p.accept_keyword("SHARED")) {
        stmt->lock = OpenStmt::Lock::Shared;
    } else if (p.accept_keyword("LOCK")) {
        PASIC_TRY(int l, read_write("LOCK"));
        stmt->lock = static_cast<OpenStmt::Lock>(l + 1);
    }
    PASIC_CHECK(p.expect_keyword("AS"));
    PASIC_TRY(stmt->number, parse_file_number(p));
    if (p.accept_keyword("LEN")) {
        PASIC_CHECK(p.expect(TokenKind::Equal, "'=' after LEN"));
        PASIC_TRY(stmt->record_length, p.parse_expression());
    }
    return stmt;
}

Result<StmtPtr> parse_close(Parser& p, const Token& kw) {
    auto stmt = make_node<CloseStmt>(kw.loc);
    while (!p.at_statement_end()) {
        PASIC_TRY(ExprPtr n, parse_file_number(p));
        stmt->numbers.push_back(std::move(n));
        if (!p.accept(TokenKind::Comma)) break;
    }
    return stmt;
}

Result<StmtPtr> parse_field(Parser& p, const Token& kw) {
    auto stmt = make_node<FieldStmt>(kw.loc);
    PASIC_TRY(stmt->number, parse_file_number(p));
    while (p.accept(TokenKind::Comma)) {
        PASIC_TRY(ExprPtr width, p.parse_expression());
        PASIC_CHECK(p.expect_keyword("AS"));
        PASIC_TRY(ExprPtr var, p.parse_lvalue());
        stmt->fields.emplace_back(std::move(width), std::move(var));
    }
    if (stmt->fields.empty()) return p.error_at(p.peek(), "expected ',' and field definitions after FIELD #n");
    return stmt;
}

// File GET/PUT; the graphics forms are in graphics_statements.cpp.
Result<StmtPtr> parse_record_io(Parser& p, const Token& kw) {
    auto stmt = make_node<RecordIoStmt>(kw.loc);
    stmt->put = kw.is_keyword("PUT");
    PASIC_TRY(stmt->number, parse_file_number(p));
    if (p.accept(TokenKind::Comma)) {
        if (!p.check(TokenKind::Comma)) {
            PASIC_TRY(stmt->record, p.parse_expression());
        }
        if (p.accept(TokenKind::Comma)) {
            PASIC_TRY(stmt->variable, p.parse_lvalue());
        }
    }
    return stmt;
}

// SEEK [#]n, position
Result<StmtPtr> parse_seek(Parser& p, const Token& kw) {
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = "SEEK";
    PASIC_TRY(ExprPtr number, parse_file_number(p));
    PASIC_CHECK(p.expect(TokenKind::Comma, "','"));
    PASIC_TRY(ExprPtr pos, p.parse_expression());
    stmt->args.push_back(std::move(number));
    stmt->args.push_back(std::move(pos));
    return stmt;
}

Result<StmtPtr> parse_lset(Parser& p, const Token& kw) {
    auto stmt = make_node<LsetStmt>(kw.loc);
    stmt->right = kw.is_keyword("RSET");
    PASIC_TRY(stmt->target, p.parse_lvalue());
    PASIC_CHECK(p.expect(TokenKind::Equal, "'='"));
    PASIC_TRY(stmt->value, p.parse_expression());
    return stmt;
}

// ------------------------------------------------------- simple commands

// Statements whose arguments are a plain optional-argument list.
Result<StmtPtr> parse_command(Parser& p, const Token& kw) {
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = to_upper(kw.text);
    PASIC_TRY(stmt->args, p.parse_optional_args());
    return stmt;
}

// NAME old$ AS new$
Result<StmtPtr> parse_name(Parser& p, const Token& kw) {
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = "NAME";
    PASIC_TRY(ExprPtr from, p.parse_expression());
    PASIC_CHECK(p.expect_keyword("AS"));
    PASIC_TRY(ExprPtr to, p.parse_expression());
    stmt->args.push_back(std::move(from));
    stmt->args.push_back(std::move(to));
    return stmt;
}

// LOCK / UNLOCK [#]n [, record | [start] TO end]: the range is parsed and
// kept, but the whole file is locked.
Result<StmtPtr> parse_lock(Parser& p, const Token& kw) {
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = to_upper(kw.text);
    PASIC_TRY(ExprPtr number, parse_file_number(p));
    stmt->args.push_back(std::move(number));
    if (p.accept(TokenKind::Comma)) {
        ExprPtr start, end;
        if (!p.check_keyword("TO")) {
            PASIC_TRY(start, p.parse_expression());
        }
        if (p.accept_keyword("TO")) {
            PASIC_TRY(end, p.parse_expression());
        }
        stmt->args.push_back(std::move(start));
        stmt->args.push_back(std::move(end));
    }
    return stmt;
}

// WIDTH [cols][, rows] (console) / WIDTH #n, width (a file) / WIDTH LPRINT width
Result<StmtPtr> parse_width(Parser& p, const Token& kw) {
    if (p.accept_keyword("LPRINT")) {
        auto stmt = make_node<CommandStmt>(kw.loc);
        stmt->keyword = "WIDTH LPRINT";
        PASIC_TRY(ExprPtr width, p.parse_expression());
        stmt->args.push_back(std::move(width));
        return stmt;
    }
    if (!p.check(TokenKind::Hash)) return parse_command(p, kw);
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = "WIDTH #";
    PASIC_TRY(ExprPtr number, parse_file_number(p));
    PASIC_CHECK(p.expect(TokenKind::Comma, "',' after the file number"));
    PASIC_TRY(ExprPtr width, p.parse_expression());
    stmt->args.push_back(std::move(number));
    stmt->args.push_back(std::move(width));
    return stmt;
}

// VIEW PRINT [top TO bottom]; graphics VIEW is in graphics_statements.cpp.
Result<StmtPtr> parse_view(Parser& p, const Token& kw) {
    PASIC_CHECK(p.expect_keyword("PRINT"));
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = "VIEW PRINT";
    if (!p.at_statement_end()) {
        PASIC_TRY(ExprPtr top, p.parse_expression());
        PASIC_CHECK(p.expect_keyword("TO"));
        PASIC_TRY(ExprPtr bottom, p.parse_expression());
        stmt->args.push_back(std::move(top));
        stmt->args.push_back(std::move(bottom));
    }
    return stmt;
}

// DEF FNname[(params)] = expression
// DEF FNname[(params)] ... FNname = value ... [EXIT DEF] ... END DEF
// A FUNCTION whose other variables are the module's (ProcedureStmt::def_fn).
Result<StmtPtr> parse_def_fn(Parser& p, const Token& kw) {
    if (p.procedure_depth() > 0) p.report(kw, "DEF FN is only allowed in module-level code");
    const Token& name = p.peek();
    if (name.kind != TokenKind::Identifier || name.text.size() < 3 || !iequals(name.text.substr(0, 2), "FN")) {
        return p.error_at(name, std::format("expected a function name starting with FN, found {}", p.describe(name)));
    }
    p.advance();
    auto stmt = make_node<ProcedureStmt>(kw.loc);
    stmt->is_function = true;
    stmt->def_fn = true;
    stmt->name = name.text;
    stmt->suffix = name.suffix;
    PASIC_TRY(stmt->params, parse_params(p));
    if (p.accept(TokenKind::Equal)) {
        auto assign = make_node<AssignStmt>(kw.loc);
        auto target = make_node<NameExpr>(name.loc);
        target->name = name.text;
        target->suffix = name.suffix;
        assign->target = std::move(target);
        PASIC_TRY(assign->value, p.parse_expression());
        stmt->body.push_back(std::move(assign));
        stmt->end_loc = kw.loc;
        return stmt;
    }
    PASIC_CHECK(p.expect_statement_end());
    const std::array<Terminator, 1> terms{{{"END", "DEF"}}};
    p.enter_procedure();
    auto block = p.parse_block(terms, "DEF FN", kw.loc);
    p.leave_procedure();
    if (!block) return std::unexpected(std::move(block.error()));
    stmt->body = std::move(block->body);
    stmt->end_loc = p.peek().loc;
    PASIC_CHECK(consume_terminator(p, terms[0]));
    return stmt;
}

// DEF SEG [= address] and DEF FN.
Result<StmtPtr> parse_def(Parser& p, const Token& kw) {
    if (!p.accept_keyword("SEG")) return parse_def_fn(p, kw);
    auto stmt = make_node<CommandStmt>(kw.loc);
    stmt->keyword = "DEF SEG";
    if (p.accept(TokenKind::Equal)) {
        PASIC_TRY(ExprPtr seg, p.parse_expression());
        stmt->args.push_back(std::move(seg));
    }
    return stmt;
}

// ------------------------------------------------------------- procedures

Result<StmtPtr> parse_procedure(Parser& p, const Token& kw, bool is_function) {
    std::string_view kind = is_function ? "FUNCTION" : "SUB";
    if (p.procedure_depth() > 0) {
        p.report(kw, std::format("{} definitions cannot be nested", kind));
    }
    auto stmt = make_node<ProcedureStmt>(kw.loc);
    stmt->is_function = is_function;
    PASIC_TRY(Token name, p.expect_name(std::format("{} name", kind)));
    if (!is_function && name.suffix != Suffix::None) {
        p.report(name, "SUB names cannot have a type suffix");
    }
    stmt->name = name.text;
    stmt->suffix = name.suffix;
    PASIC_TRY(stmt->params, parse_params(p));
    stmt->is_static = p.accept_keyword("STATIC");
    PASIC_CHECK(p.expect_statement_end());

    const std::array<Terminator, 1> terms{{{"END", kind}}};
    p.enter_procedure();
    auto block = p.parse_block(terms, kind, kw.loc);
    p.leave_procedure();
    if (!block) return std::unexpected(std::move(block.error()));
    stmt->body = std::move(block->body);
    stmt->end_loc = p.peek().loc;
    PASIC_CHECK(consume_terminator(p, terms[0]));
    return stmt;
}

Result<StmtPtr> parse_sub(Parser& p, const Token& kw) { return parse_procedure(p, kw, false); }
Result<StmtPtr> parse_function(Parser& p, const Token& kw) { return parse_procedure(p, kw, true); }

Result<StmtPtr> parse_exit(Parser& p, const Token& kw) {
    auto stmt = make_node<ExitStmt>(kw.loc);
    if (p.accept_keyword("FOR")) {
        stmt->kind = ExitStmt::Kind::For;
    } else if (p.accept_keyword("DO")) {
        stmt->kind = ExitStmt::Kind::Do;
    } else if (p.accept_keyword("SUB")) {
        stmt->kind = ExitStmt::Kind::Sub;
    } else if (p.accept_keyword("FUNCTION") || p.accept_keyword("DEF")) {
        stmt->kind = ExitStmt::Kind::Function;
    } else {
        return p.error_at(p.peek(), std::format("expected FOR, DO, SUB, FUNCTION, or DEF after EXIT, found {}",
                                                p.describe(p.peek())));
    }
    return stmt;
}

// ------------------------------------------------------------ control flow

// IF cond THEN <newline> ... [ELSEIF cond THEN ...] [ELSE ...] END IF
// IF cond THEN stmts [ELSE stmts]
// IF cond THEN 100 [ELSE 200]       IF cond GOTO label
Result<StmtPtr> parse_if(Parser& p, const Token& kw) {
    auto stmt = make_node<IfStmt>(kw.loc);
    IfBranch first;
    PASIC_TRY(first.condition, p.parse_expression());

    // Single-line forms with a jump target: THEN 100 / GOTO label.
    auto inline_target = [&](StmtList& body) -> Result<bool> {
        if (p.check(TokenKind::Integer)) {
            auto go = make_node<GotoStmt>(p.peek().loc);
            PASIC_TRY(go->target, p.parse_label_ref());
            body.push_back(std::move(go));
            return true;
        }
        return false;
    };

    if (p.check_keyword("GOTO")) {
        Token go_kw = p.advance();
        auto go = make_node<GotoStmt>(go_kw.loc);
        PASIC_TRY(go->target, p.parse_label_ref());
        first.body.push_back(std::move(go));
        stmt->single_line = true;
    } else {
        PASIC_CHECK(p.expect_keyword("THEN"));
        bool block_form = p.check(TokenKind::Newline) || p.check(TokenKind::Eof) || p.check(TokenKind::Comment);
        if (block_form) {
            static constexpr std::array<Terminator, 3> terms{{{"ELSEIF", ""}, {"ELSE", ""}, {"END", "IF"}}};
            stmt->branches.push_back(std::move(first));
            PASIC_TRY(BlockResult block, p.parse_block(terms, "IF", kw.loc));
            stmt->branches.back().body = std::move(block.body);
            std::size_t term = block.terminator;
            while (term == 0) {  // ELSEIF
                p.advance();
                IfBranch branch;
                PASIC_TRY(branch.condition, p.parse_expression());
                PASIC_CHECK(p.expect_keyword("THEN"));
                PASIC_CHECK(p.expect_statement_end());
                PASIC_TRY(BlockResult next, p.parse_block(terms, "IF", kw.loc));
                branch.body = std::move(next.body);
                stmt->branches.push_back(std::move(branch));
                term = next.terminator;
            }
            if (term == 1) {  // ELSE
                p.advance();  // ELSE
                PASIC_CHECK(p.expect_statement_end());
                static constexpr std::array<Terminator, 1> end_if{{{"END", "IF"}}};
                // An ELSEIF after ELSE is reported as "ELSEIF without IF" by its handler.
                PASIC_TRY(BlockResult rest, p.parse_block(end_if, "IF", kw.loc));
                stmt->else_body = std::move(rest.body);
            }
            PASIC_CHECK(consume_terminator(p, {"END", "IF"}));
            return stmt;
        }
        stmt->single_line = true;
        PASIC_TRY(bool jumped, inline_target(first.body));
        if (!jumped) {
            PASIC_TRY(first.body, p.parse_inline_statements(true));
        }
    }

    stmt->branches.push_back(std::move(first));
    if (p.accept_keyword("ELSE")) {
        StmtList else_body;
        PASIC_TRY(bool jumped, inline_target(else_body));
        if (!jumped) {
            PASIC_TRY(else_body, p.parse_inline_statements(false));
        }
        stmt->else_body = std::move(else_body);
    }
    return stmt;
}

Result<CaseTest> parse_case_test(Parser& p) {
    CaseTest test;
    bool has_is = p.accept_keyword("IS");
    BinaryOp rel{};
    bool has_rel = true;
    switch (p.peek().kind) {
        case TokenKind::Equal: rel = BinaryOp::Eq; break;
        case TokenKind::NotEqual: rel = BinaryOp::Ne; break;
        case TokenKind::Less: rel = BinaryOp::Lt; break;
        case TokenKind::LessEqual: rel = BinaryOp::Le; break;
        case TokenKind::Greater: rel = BinaryOp::Gt; break;
        case TokenKind::GreaterEqual: rel = BinaryOp::Ge; break;
        default: has_rel = false; break;
    }
    if (has_is && !has_rel) {
        return p.error_at(p.peek(), std::format("expected relational operator after CASE IS, found {}",
                                                p.describe(p.peek())));
    }
    if (has_rel) {
        p.advance();
        test.kind = CaseTest::Kind::Is;
        test.relation = rel;
        PASIC_TRY(test.first, p.parse_expression());
        return test;
    }
    PASIC_TRY(test.first, p.parse_expression());
    if (p.accept_keyword("TO")) {
        test.kind = CaseTest::Kind::Range;
        PASIC_TRY(test.last, p.parse_expression());
    }
    return test;
}

Result<StmtPtr> parse_select(Parser& p, const Token& kw) {
    PASIC_CHECK(p.expect_keyword("CASE"));
    auto stmt = make_node<SelectStmt>(kw.loc);
    PASIC_TRY(stmt->selector, p.parse_expression());
    PASIC_CHECK(p.expect_statement_end());

    static constexpr std::array<Terminator, 2> terms{{{"CASE", ""}, {"END", "SELECT"}}};
    PASIC_TRY(BlockResult block, p.parse_block(terms, "SELECT CASE", kw.loc));
    for (const auto& s : block.body) {
        if (!dynamic_cast<RemStmt*>(s.get())) {
            p.report(s->loc, "statements are not allowed between SELECT CASE and the first CASE");
            break;
        }
    }
    std::size_t term = block.terminator;
    bool seen_else = false;
    while (term == 0) {
        Token case_kw = p.advance();
        if (seen_else) p.report(case_kw, "CASE after CASE ELSE");
        CaseClause clause;
        clause.loc = case_kw.loc;
        if (p.accept_keyword("ELSE")) {
            clause.is_else = true;
            seen_else = true;
        } else {
            do {
                PASIC_TRY(CaseTest test, parse_case_test(p));
                clause.tests.push_back(std::move(test));
            } while (p.accept(TokenKind::Comma));
        }
        PASIC_CHECK(p.expect_statement_end());
        PASIC_TRY(BlockResult body, p.parse_block(terms, "SELECT CASE", kw.loc));
        clause.body = std::move(body.body);
        stmt->cases.push_back(std::move(clause));
        term = body.terminator;
    }
    PASIC_CHECK(consume_terminator(p, terms[1]));
    return stmt;
}

// FOREACH [key, ...,] value IN source (designs/FOREACH.md).
Result<StmtPtr> parse_foreach(Parser& p, const Token& kw) {
    auto stmt = make_node<ForEachStmt>(kw.loc);
    do {
        PASIC_TRY(ExprPtr target, p.parse_lvalue());
        stmt->targets.push_back(std::move(target));
    } while (p.accept(TokenKind::Comma));
    PASIC_CHECK(p.expect_keyword("IN"));
    PASIC_TRY(stmt->source, p.parse_expression());
    PASIC_CHECK(p.expect_statement_end());

    static constexpr std::array<Terminator, 1> terms{{{"NEXT", ""}}};
    PASIC_TRY(BlockResult block, p.parse_block(terms, "FOREACH", kw.loc));
    stmt->body = std::move(block.body);

    // NEXT [value], or the remainder of an enclosing `NEXT j, value`.
    bool continued = p.take_pending_next();
    if (!continued) p.advance();  // NEXT
    if (continued || (p.check(TokenKind::Identifier) && !p.is_reserved(p.peek()))) {
        PASIC_TRY(Token next_var, p.expect_name("loop variable after NEXT"));
        auto* value = dynamic_cast<const NameExpr*>(stmt->targets.back().get());
        if (!value || value->has_parens || !iequals(next_var.text, value->name) || next_var.suffix != value->suffix) {
            p.report(next_var, std::format("NEXT {}{} does not match the FOREACH value variable", next_var.text,
                                           lexer::suffix_text(next_var.suffix)));
        }
        if (p.check(TokenKind::Comma)) {
            Token comma = p.advance();
            p.set_pending_next(comma.loc);
        }
    }
    return stmt;
}

Result<StmtPtr> parse_for(Parser& p, const Token& kw) {
    // FOR EACH ... IN: a FOREACH (unless EACH is the counter: FOR each = ...).
    if (p.peek().kind == TokenKind::Identifier && p.peek().suffix == lexer::Suffix::None &&
        p.peek().is_keyword("EACH") && !p.check(TokenKind::Equal, 1)) {
        p.advance();
        return parse_foreach(p, kw);
    }
    auto stmt = make_node<ForStmt>(kw.loc);
    PASIC_TRY(Token var, p.expect_name("loop variable"));
    stmt->counter = make_node<NameExpr>(var.loc);
    stmt->counter->name = var.text;
    stmt->counter->suffix = var.suffix;
    PASIC_CHECK(p.expect(TokenKind::Equal, "'='"));
    PASIC_TRY(stmt->start, p.parse_expression());
    PASIC_CHECK(p.expect_keyword("TO"));
    PASIC_TRY(stmt->end, p.parse_expression());
    if (p.accept_keyword("STEP")) {
        PASIC_TRY(stmt->step, p.parse_expression());
    }
    PASIC_CHECK(p.expect_statement_end());

    static constexpr std::array<Terminator, 1> terms{{{"NEXT", ""}}};
    PASIC_TRY(BlockResult block, p.parse_block(terms, "FOR", kw.loc));
    stmt->body = std::move(block.body);

    // Either `NEXT [var]`, or the remainder of an enclosing `NEXT j, var`.
    bool continued = p.take_pending_next();
    if (!continued) p.advance();  // NEXT
    if (continued || (p.check(TokenKind::Identifier) && !p.is_reserved(p.peek()))) {
        PASIC_TRY(Token next_var, p.expect_name("loop variable after NEXT"));
        if (!iequals(next_var.text, var.text) || next_var.suffix != var.suffix) {
            p.report(next_var, std::format("NEXT {}{} does not match FOR {}{}", next_var.text,
                                                    lexer::suffix_text(next_var.suffix), var.text,
                                                    lexer::suffix_text(var.suffix)));
        }
        if (p.check(TokenKind::Comma)) {
            Token comma = p.advance();
            p.set_pending_next(comma.loc);
        }
    }
    return stmt;
}

Result<StmtPtr> parse_while(Parser& p, const Token& kw) {
    auto stmt = make_node<WhileStmt>(kw.loc);
    PASIC_TRY(stmt->condition, p.parse_expression());
    PASIC_CHECK(p.expect_statement_end());
    static constexpr std::array<Terminator, 1> terms{{{"WEND", ""}}};
    PASIC_TRY(BlockResult block, p.parse_block(terms, "WHILE", kw.loc));
    stmt->body = std::move(block.body);
    p.advance();  // WEND
    return stmt;
}

Result<StmtPtr> parse_do(Parser& p, const Token& kw) {
    auto stmt = make_node<DoStmt>(kw.loc);
    if (p.accept_keyword("WHILE")) {
        stmt->test = DoStmt::Test::PreWhile;
    } else if (p.accept_keyword("UNTIL")) {
        stmt->test = DoStmt::Test::PreUntil;
    }
    if (stmt->test != DoStmt::Test::None) {
        PASIC_TRY(stmt->condition, p.parse_expression());
    }
    PASIC_CHECK(p.expect_statement_end());
    static constexpr std::array<Terminator, 1> terms{{{"LOOP", ""}}};
    PASIC_TRY(BlockResult block, p.parse_block(terms, "DO", kw.loc));
    stmt->body = std::move(block.body);
    p.advance();  // LOOP
    if (p.check_keyword("WHILE") || p.check_keyword("UNTIL")) {
        Token t = p.advance();
        if (stmt->test != DoStmt::Test::None) {
            p.report(t, "DO and LOOP cannot both have a condition");
        }
        stmt->test = t.is_keyword("WHILE") ? DoStmt::Test::PostWhile : DoStmt::Test::PostUntil;
        PASIC_TRY(stmt->condition, p.parse_expression());
    }
    return stmt;
}

// ------------------------------------------------- diagnostics-only types

StatementType unmatched(std::string keyword, std::string opener) {
    return {keyword,
            [keyword, opener](Parser& p, const Token& kw) -> Result<StmtPtr> {
                return p.error_at(kw, std::format("{} without {}", keyword, opener));
            },
            {}};
}

StatementType excluded(std::string keyword, std::string reason) {
    return {keyword,
            [keyword, reason](Parser& p, const Token& kw) -> Result<StmtPtr> {
                return p.error_at(kw, std::format("{} is not supported in PASIC ({})", keyword, reason));
            },
            {}};
}


}  // namespace

void register_core_statements(StatementRegistry& r) {
    r.add({"LET", parse_let, {}});
    r.add({"PRINT", parse_print, {"USING"}});
    r.add({"WRITE", parse_write, {}});
    r.add({"INPUT", parse_input, {}});
    r.add({"LINE", parse_line, {}});
    r.add({"END", parse_end, {}});
    r.add({"STOP", parse_stop, {}});
    r.add({"SYSTEM", parse_system, {}});
    r.add({"IF", parse_if, {"THEN", "ELSE", "ELSEIF"}});
    r.add({"SELECT", parse_select, {"CASE", "IS"}});
    r.add({"FOR", parse_for, {"TO", "STEP"}});
    r.add({"FOREACH", parse_foreach, {}});
    r.add({"METHOD", parse_command, {}});
    // PHP arrays (designs/PHPARRAYS.md); APPEND is also OPEN's mode.
    for (std::string kw : {"APPEND", "REMOVE", "FROMARRAY"}) r.add({kw, parse_command, {}});
    r.add({"WHILE", parse_while, {}});
    r.add({"DO", parse_do, {"UNTIL"}});
    r.add({"EXIT", parse_exit, {}});
    r.add({"GOTO", parse_goto, {}});
    r.add({"GOSUB", parse_gosub, {}});
    r.add({"RETURN", parse_return, {}});
    r.add({"ON", parse_on, {}});
    r.add({"RESUME", parse_resume, {}});
    r.add({"ERROR", parse_error, {}});
    r.add({"DATA", parse_data, {}});
    r.add({"READ", parse_read, {}});
    r.add({"RESTORE", parse_restore, {}});
    r.add({"CONST", parse_const, {}});
    r.add({"DIM", parse_dim, {"AS"}});
    r.add({"SHARED", parse_shared, {}});
    r.add({"STATIC", parse_static, {}});
    r.add({"OPTION", parse_option, {"BASE"}});
    for (std::string kw : {"DEFINT", "DEFLNG", "DEFDBL", "DEFSNG", "DEFSTR"}) {
        r.add({kw, parse_deftype, {}});
    }
    r.add({"DECLARE", parse_declare, {}});
    r.add({"SUB", parse_sub, {}});
    r.add({"FUNCTION", parse_function, {}});
    r.add({"CALL", parse_call, {}});
    r.add({"SWAP", parse_swap, {}});
    r.add({"RANDOMIZE", parse_randomize, {}});
    r.add({"LOAD", parse_load, {}});
    r.add({"REDIM", parse_dim, {"PRESERVE"}});
    r.add({"TYPE", parse_type, {}});
    r.add({"OPEN", parse_open, {"ACCESS", "APPEND", "BINARY", "OUTPUT", "RANDOM"}});
    r.add({"CLOSE", parse_close, {}});
    r.add({"FIELD", parse_field, {}});
    r.add({"GET", parse_record_io, {}});
    r.add({"PUT", parse_record_io, {}});
    r.add({"LSET", parse_lset, {}});
    r.add({"RSET", parse_lset, {}});
    r.add({"KILL", parse_command, {}});
    r.add({"WIDTH", parse_width, {}});
    r.add({"SLEEP", parse_command, {}});
    // Added after programs may have used these words as names: soft keywords.
    r.add({"NAME", parse_name, {}, true});
    r.add({"LOCK", parse_lock, {}, true});
    r.add({"UNLOCK", parse_lock, {}, true});
    for (std::string kw : {"FILES", "RESET", "CLEAR", "MKDIR", "CHDIR", "RMDIR", "ENVIRON", "TRON", "TROFF"}) {
        r.add({kw, parse_command, {}, true});
    }
    r.add({"LPRINT", parse_lprint, {}});
    // Console and DOS-compatibility statements. They always parse; the
    // compiler accepts them only when the console capability is available
    // (PHP CLI), see DESIGN.md section 14.9.
    for (std::string kw : {"CLS", "LOCATE", "COLOR", "SCREEN", "BEEP", "POKE", "PLAY", "SOUND"}) {
        r.add({kw, parse_command, {}});
    }
    r.add({"VIEW", parse_view, {}});
    r.add({"DEF", parse_def, {"SEG"}});

    // Block terminators reached outside their block.
    r.add(unmatched("NEXT", "FOR"));
    r.add(unmatched("WEND", "WHILE"));
    r.add(unmatched("LOOP", "DO"));
    r.add(unmatched("ELSE", "IF"));
    r.add(unmatched("ELSEIF", "IF"));
    r.add(unmatched("CASE", "SELECT CASE"));

    // Excluded QuickBASIC statements (DESIGN.md section 14.8).
    r.add(excluded("KEY", "keyboard event trapping"));
    // TIMER ON, PEN OFF, ...: soft, so that pen = 3 and the TIMER function still work.
    for (std::string kw : {"TIMER", "PEN", "STRIG", "COM", "UEVENT"}) {
        StatementType t = excluded(kw, "event trapping");
        t.soft = true;
        r.add(std::move(t));
    }
    r.add(excluded("IOCTL", "DOS devices"));
    for (std::string kw : {"BLOAD", "BSAVE", "OUT", "WAIT"}) r.add(excluded(kw, "memory and hardware access"));
    for (std::string kw : {"SHELL", "CHAIN", "COMMON", "RUN"}) r.add(excluded(kw, "DOS process model; use LOAD or PHP functions"));

    r.add({"ERASE", parse_command, {}});
    r.add({"SEEK", parse_seek, {}});

    // Graphics (designs/GRAPHICS.md): extends LINE, VIEW, GET, PUT, SCREEN.
    register_graphics_statements(r);
}

}  // namespace pasic::parser
