
module;
export module pasic.lexer:lexer;

import std;

export import pasic.common;
import :token;

export namespace pasic::lexer {

// Tokenizes a whole PASIC source buffer. Tokens reference the buffer through
// string_views, so the buffer must outlive the returned tokens and any AST
// built from them.
//
// Lexical rules (DESIGN.md sections 4 and 5.1):
//  - Keywords and names are case-insensitive; identifiers are a letter
//    followed by letters, digits, '.', or '_', plus an optional suffix
//    $ % & # ! @. ('_' is a PASIC addition, needed for PHP names.)
//  - `REM` and `'` start a comment running to end of line.
//  - `DATA` captures its raw item text up to an unquoted ':' or end of line.
//  - `_` at the end of a line (optionally followed by spaces) continues it.
//  - `?` is shorthand for PRINT.
//  - Numbers: 12, 1.5, .5, 1E3, 2D-4, &H1F, &O17, optional type suffix.
//  - A file may start with a PHP guard header that stops PHP when the file
//    runs without PASIC: `<?php exit("..."); __halt_compiler(); ?>`
//    (DESIGN.md section 4.1). It produces no tokens.
class Lexer {
public:
    explicit Lexer(std::string_view source, std::uint32_t file = 0) : src_(source), file_(file) {}

    // Returns all tokens, terminated by an Eof token, or the first lexical error.
    Result<std::vector<Token>> tokenize();

private:
    Result<Token> next_token();
    Result<void> skip_php_header();
    Result<Token> lex_number();
    Result<Token> lex_amp_number();
    Result<Token> lex_identifier();
    Result<Token> lex_string();
    Token lex_rest_of_line(TokenKind kind, std::size_t body_start);
    Token lex_data(std::size_t body_start);

    bool at_end() const { return pos_ >= src_.size(); }
    char peek(std::size_t ahead = 0) const {
        return pos_ + ahead < src_.size() ? src_[pos_ + ahead] : '\0';
    }
    void advance(std::size_t n = 1);
    SourceLocation here() const { return {line_, column_, file_}; }
    // Skips spaces, tabs, and `_` line continuations.
    Result<void> skip_blanks();

    std::string_view src_;
    std::size_t pos_ = 0;
    std::uint32_t file_ = 0;
    std::uint32_t line_ = 1;
    std::uint32_t column_ = 1;
    bool line_start_ = true;
    TokenKind last_kind_ = TokenKind::Newline;
};

}  // namespace pasic::lexer
