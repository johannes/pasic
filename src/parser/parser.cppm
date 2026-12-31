// Recursive-descent parser over the token stream (DESIGN.md section 3.1).
// Exception-free: errors are returned as Result values. Statement-level
// errors are collected, the parser skips to the next line, and parsing
// continues, so one run reports several errors.

module;
export module pasic.parser:parser;

import std;

export import pasic.ast;
export import pasic.common;
export import pasic.lexer;
import :registry;

export namespace pasic::parser {

using lexer::Token;
using lexer::TokenKind;

// A keyword sequence that ends a block, e.g. {"END", "IF"} or {"NEXT", ""}.
struct Terminator {
    std::string_view first;
    std::string_view second;
};

struct BlockResult {
    ast::StmtList body;
    std::size_t terminator = 0;  // index into the terminator list
};

class Parser {
public:
    Parser(std::vector<Token> tokens, const StatementRegistry& registry);

    std::expected<ast::Program, std::vector<Diagnostic>> parse_program();

    // ---- API for statement handlers ---------------------------------------

    const Token& peek(std::size_t ahead = 0) const;
    const Token& advance();
    bool check(TokenKind kind, std::size_t ahead = 0) const { return peek(ahead).kind == kind; }
    bool assignment_follows() const;
    bool accept(TokenKind kind);
    Result<Token> expect(TokenKind kind, std::string_view what);

    bool check_keyword(std::string_view kw, std::size_t ahead = 0) const;
    bool accept_keyword(std::string_view kw);
    Result<void> expect_keyword(std::string_view kw);

    // True at ':', end of line, end of file, a comment, or ELSE (which ends
    // the THEN part of a single-line IF).
    bool at_statement_end() const;
    Result<void> expect_statement_end();

    bool is_reserved(const Token& tok) const;

    Result<ast::ExprPtr> parse_expression();
    Result<ast::ExprList> parse_expression_list();
    // A variable, array element, or record field: `A`, `A%(1, 2)`, `A(1).F`.
    Result<ast::ExprPtr> parse_lvalue();
    // Optional argument list `[expr] [, [expr]] ...` up to the statement end;
    // omitted arguments are null (LOCATE , , 1).
    Result<ast::ExprList> parse_optional_args();
    // A name that is not reserved; returns its token.
    Result<Token> expect_name(std::string_view what);
    Result<ast::LabelRef> parse_label_ref();

    // Parses statements across lines until one of `terminators` starts a
    // statement. The terminator is left unconsumed. Reaching end of file is
    // an error reported at the opening statement.
    Result<BlockResult> parse_block(std::span<const Terminator> terminators,
                                    std::string_view opener, SourceLocation opener_loc);

    // Parses ':'-separated statements up to end of line (or ELSE, when
    // `stop_at_else`), for single-line IF.
    Result<ast::StmtList> parse_inline_statements(bool stop_at_else);

    // `NEXT j, i` closes two FOR loops. After the inner FOR consumes `NEXT j,`
    // it marks a pending NEXT, which the enclosing FOR then takes.
    void set_pending_next(SourceLocation loc) { pending_next_ = true; pending_next_loc_ = loc; }
    bool take_pending_next();

    int procedure_depth() const { return procedure_depth_; }
    void enter_procedure() { ++procedure_depth_; }
    void leave_procedure() { --procedure_depth_; }

    std::unexpected<Diagnostic> error_at(const Token& tok, std::string message) const;
    // Records an error without aborting the current statement, for problems
    // that do not prevent parsing the rest of it.
    void report(const Token& tok, std::string message);
    void report(SourceLocation loc, std::string message);
    std::string describe(const Token& tok) const;

private:
    Result<ast::StmtPtr> parse_statement();
    Result<ast::StmtPtr> parse_assignment_or_call();
    Result<BlockResult> parse_statements(std::span<const Terminator> terminators,
                                         std::string_view opener, SourceLocation opener_loc,
                                         bool top_level);
    void recover();

    // Expression precedence levels, lowest first (DESIGN.md section 5.1).
    Result<ast::ExprPtr> parse_imp();
    Result<ast::ExprPtr> parse_eqv();
    Result<ast::ExprPtr> parse_xor();
    Result<ast::ExprPtr> parse_or();
    Result<ast::ExprPtr> parse_and();
    Result<ast::ExprPtr> parse_not();
    Result<ast::ExprPtr> parse_comparison();
    Result<ast::ExprPtr> parse_additive();
    Result<ast::ExprPtr> parse_mod();
    Result<ast::ExprPtr> parse_intdiv();
    Result<ast::ExprPtr> parse_multiplicative();
    Result<ast::ExprPtr> parse_unary();
    Result<ast::ExprPtr> parse_power();
    Result<ast::ExprPtr> parse_power_operand();
    Result<ast::ExprPtr> parse_primary();
    Result<ast::ExprPtr> parse_php_name();
    Result<void> parse_call_args(bool& has_parens, ast::ExprList& args, bool file_numbers = false);
    Result<ast::ExprPtr> parse_members(ast::ExprPtr base);

    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    const StatementRegistry& registry_;
    std::vector<Diagnostic> diagnostics_;
    // Terminator lists of the blocks currently being parsed, innermost last.
    std::vector<std::span<const Terminator>> open_blocks_;
    bool pending_next_ = false;
    SourceLocation pending_next_loc_;
    int procedure_depth_ = 0;
};

}  // namespace pasic::parser
