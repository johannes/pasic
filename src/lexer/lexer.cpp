module;

#include "common/macros.hpp"


module pasic.lexer;

import std;

import :lexer;

namespace pasic::lexer {

namespace {

bool is_alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex_digit(char c) {
    return is_digit(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
}
bool is_blank(char c) { return c == ' ' || c == '\t'; }
bool is_eol(char c) { return c == '\n' || c == '\r'; }

Suffix suffix_from_char(char c) {
    switch (c) {
        case '$': return Suffix::String;
        case '%': return Suffix::Integer;
        case '&': return Suffix::Long;
        case '#': return Suffix::Double;
        case '!': return Suffix::Single;
        case '@': return Suffix::Opaque;
        default: return Suffix::None;
    }
}

int digit_value(char c) {
    if (is_digit(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

}  // namespace

std::string_view suffix_text(Suffix s) {
    switch (s) {
        case Suffix::None: return "";
        case Suffix::String: return "$";
        case Suffix::Integer: return "%";
        case Suffix::Long: return "&";
        case Suffix::Double: return "#";
        case Suffix::Single: return "!";
        case Suffix::Opaque: return "@";
    }
    return "";
}

std::string_view token_kind_name(TokenKind k) {
    switch (k) {
        case TokenKind::Eof: return "end of file";
        case TokenKind::Newline: return "end of line";
        case TokenKind::Identifier: return "identifier";
        case TokenKind::Integer: return "integer";
        case TokenKind::Float: return "number";
        case TokenKind::String: return "string";
        case TokenKind::Comment: return "comment";
        case TokenKind::DataText: return "DATA";
        case TokenKind::Plus: return "'+'";
        case TokenKind::Minus: return "'-'";
        case TokenKind::Star: return "'*'";
        case TokenKind::Slash: return "'/'";
        case TokenKind::Backslash: return "'\\'";
        case TokenKind::Caret: return "'^'";
        case TokenKind::Equal: return "'='";
        case TokenKind::NotEqual: return "'<>'";
        case TokenKind::Less: return "'<'";
        case TokenKind::LessEqual: return "'<='";
        case TokenKind::Greater: return "'>'";
        case TokenKind::GreaterEqual: return "'>='";
        case TokenKind::LParen: return "'('";
        case TokenKind::RParen: return "')'";
        case TokenKind::Comma: return "','";
        case TokenKind::Semicolon: return "';'";
        case TokenKind::Colon: return "':'";
        case TokenKind::Hash: return "'#'";
        case TokenKind::Dot: return "'.'";
    }
    return "?";
}

bool Token::is_keyword(std::string_view kw) const {
    return kind == TokenKind::Identifier && suffix == Suffix::None && iequals(text, kw);
}

void Lexer::advance(std::size_t n) {
    for (std::size_t i = 0; i < n && pos_ < src_.size(); ++i) {
        ++pos_;
        ++column_;
    }
}

Result<void> Lexer::skip_blanks() {
    for (;;) {
        while (is_blank(peek())) advance();
        if (peek() != '_') return {};
        // `_` continues the line if only blanks follow it.
        std::size_t look = 1;
        while (is_blank(peek(look))) ++look;
        char after = peek(look);
        if (!is_eol(after) && pos_ + look < src_.size()) {
            return make_error(here(), "unexpected character '_'");
        }
        advance(look);
        if (peek() == '\r') advance();
        if (peek() == '\n') advance();
        ++line_;
        column_ = 1;
    }
}

Result<std::vector<Token>> Lexer::tokenize() {
    std::vector<Token> tokens;
    if (src_.starts_with("<?")) PASIC_CHECK(skip_php_header());
    for (;;) {
        PASIC_TRY(Token tok, next_token());
        last_kind_ = tok.kind;
        bool done = tok.kind == TokenKind::Eof;
        tokens.push_back(tok);
        if (done) break;
    }
    return tokens;
}

// The PHP guard header (DESIGN.md section 4.1), at the start of the file:
//
//   "<?" ["php" ws] {statement} "__halt_compiler" "(" ")" end
//   statement := ("exit" | "die") "(" string ")" ";"
//              | "http_response_code" "(" integer ")" ";"
//   end       := ";" ["?>"] | "?>"
//
// with any whitespace, line breaks included, between the parts. Keywords are
// case-insensitive, as in PHP. The string is a PHP literal, single- or
// double-quoted; PASIC skips it. The header ends its line: the program
// starts on the next one.
Result<void> Lexer::skip_php_header() {
    auto newline_at = [&]() -> std::size_t {  // length of a line break here, or 0
        if (peek() == '\r') return peek(1) == '\n' ? 2 : 1;
        return peek() == '\n' ? 1 : 0;
    };
    auto skip_ws = [&] {
        for (;;) {
            if (is_blank(peek())) {
                advance();
            } else if (std::size_t n = newline_at()) {
                pos_ += n;
                ++line_;
                column_ = 1;
            } else {
                return;
            }
        }
    };
    auto is_word_char = [](char c) { return is_alpha(c) || is_digit(c) || c == '_'; };
    auto word = [&](std::string_view kw) {
        if (pos_ + kw.size() > src_.size() || !iequals(src_.substr(pos_, kw.size()), kw)) return false;
        if (is_word_char(peek(kw.size()))) return false;
        advance(kw.size());
        return true;
    };
    auto fail = [&](std::string_view what) {
        return make_error(here(), std::format("invalid PHP header: expected {}", what));
    };
    auto expect = [&](char c) -> Result<void> {
        skip_ws();
        if (peek() != c) return fail(std::format("'{}'", c));
        advance();
        return {};
    };

    advance(2);  // <?
    if (word("php")) {
        if (!is_blank(peek()) && !newline_at()) return fail("whitespace after '<?php'");
    }
    for (;;) {
        skip_ws();
        if (word("__halt_compiler")) break;
        if (word("exit") || word("die")) {
            PASIC_CHECK(expect('('));
            skip_ws();
            char quote = peek();
            if (quote != '"' && quote != '\'') return fail("a string in quotes");
            SourceLocation opening = here();
            advance();
            for (;;) {
                if (at_end()) return make_error(opening, "invalid PHP header: unterminated string");
                if (peek() == quote) break;
                if (peek() == '\\') {
                    advance();  // the escaped character below is skipped too, even a quote
                    if (at_end()) continue;
                }
                if (std::size_t n = newline_at()) {
                    pos_ += n;
                    ++line_;
                    column_ = 1;
                } else {
                    advance();
                }
            }
            advance();
        } else if (word("http_response_code")) {
            PASIC_CHECK(expect('('));
            skip_ws();
            if (!is_digit(peek())) return fail("an HTTP status code");
            while (is_digit(peek())) advance();
        } else {
            return fail("'__halt_compiler();' (or 'exit(\"...\");' or 'http_response_code(...);' before it)");
        }
        PASIC_CHECK(expect(')'));
        PASIC_CHECK(expect(';'));
    }
    PASIC_CHECK(expect('('));
    PASIC_CHECK(expect(')'));
    skip_ws();
    std::uint32_t line = line_;
    if (peek() == ';') {
        advance();
        line = line_;
        skip_ws();
    } else if (peek() != '?' || peek(1) != '>') {
        return fail("';' or '?>' after '__halt_compiler()'");
    }
    if (peek() == '?' && peek(1) == '>') {
        advance(2);
        line = line_;
        while (is_blank(peek())) advance();
    } else if (line_ != line || at_end()) {
        return {};  // no closing tag; the program starts on a later line
    }
    if (at_end()) return {};
    std::size_t n = newline_at();
    if (!n) return make_error(here(), "invalid PHP header: the program must start on the line after it");
    pos_ += n;
    ++line_;
    column_ = 1;
    return {};
}

Result<Token> Lexer::next_token() {
    PASIC_CHECK(skip_blanks());

    Token tok;
    tok.loc = here();
    tok.line_start = line_start_;
    std::size_t start = pos_;

    auto finish = [&](TokenKind kind, std::size_t len) {
        advance(len);
        tok.kind = kind;
        tok.text = src_.substr(start, pos_ - start);
        line_start_ = false;
        return tok;
    };

    if (at_end()) {
        tok.kind = TokenKind::Eof;
        return tok;
    }

    char c = peek();
    if (is_eol(c)) {
        std::size_t len = (c == '\r' && peek(1) == '\n') ? 2 : 1;
        Token nl = finish(TokenKind::Newline, len);
        ++line_;
        column_ = 1;
        line_start_ = true;
        return nl;
    }

    if (is_digit(c) || (c == '.' && is_digit(peek(1)))) {
        PASIC_TRY(Token num, lex_number());
        num.line_start = tok.line_start;
        line_start_ = false;
        return num;
    }
    if (c == '&') {
        PASIC_TRY(Token num, lex_amp_number());
        num.line_start = tok.line_start;
        line_start_ = false;
        return num;
    }
    if (is_alpha(c)) {
        PASIC_TRY(Token id, lex_identifier());
        id.line_start = tok.line_start;
        line_start_ = false;
        return id;
    }
    if (c == '"') {
        PASIC_TRY(Token str, lex_string());
        str.line_start = tok.line_start;
        line_start_ = false;
        return str;
    }
    if (c == '\'') {
        Token comment = lex_rest_of_line(TokenKind::Comment, pos_ + 1);
        comment.line_start = tok.line_start;
        line_start_ = false;
        return comment;
    }
    // `a(1).Field`: after ')', a dot followed by a letter is member access.
    // (After a name, the dot is part of the name: `rec.Field`.)
    if (c == '.' && last_kind_ == TokenKind::RParen && is_alpha(peek(1))) {
        return finish(TokenKind::Dot, 1);
    }
    if (c == '?') {
        Token print = finish(TokenKind::Identifier, 1);
        print.text = "PRINT";
        return print;
    }

    char n = peek(1);
    switch (c) {
        case '+': return finish(TokenKind::Plus, 1);
        case '-': return finish(TokenKind::Minus, 1);
        case '*': return finish(TokenKind::Star, 1);
        case '/': return finish(TokenKind::Slash, 1);
        case '\\': return finish(TokenKind::Backslash, 1);
        case '^': return finish(TokenKind::Caret, 1);
        case '(': return finish(TokenKind::LParen, 1);
        case ')': return finish(TokenKind::RParen, 1);
        case ',': return finish(TokenKind::Comma, 1);
        case ';': return finish(TokenKind::Semicolon, 1);
        case ':': return finish(TokenKind::Colon, 1);
        case '#': return finish(TokenKind::Hash, 1);
        case '=':
            if (n == '<') return finish(TokenKind::LessEqual, 2);
            if (n == '>') return finish(TokenKind::GreaterEqual, 2);
            return finish(TokenKind::Equal, 1);
        case '<':
            if (n == '>') return finish(TokenKind::NotEqual, 2);
            if (n == '=') return finish(TokenKind::LessEqual, 2);
            return finish(TokenKind::Less, 1);
        case '>':
            if (n == '<') return finish(TokenKind::NotEqual, 2);
            if (n == '=') return finish(TokenKind::GreaterEqual, 2);
            return finish(TokenKind::Greater, 1);
        default: break;
    }

    if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) >= 0x7f) {
        return make_error(here(), std::format("unexpected character 0x{:02X}",
                                              static_cast<unsigned char>(c)));
    }
    return make_error(here(), std::format("unexpected character '{}'", c));
}

Result<Token> Lexer::lex_number() {
    Token tok;
    tok.loc = here();
    std::size_t start = pos_;
    bool is_float = false;

    while (is_digit(peek())) advance();
    if (peek() == '.') {
        is_float = true;
        advance();
        while (is_digit(peek())) advance();
    }
    char e = peek();
    if (e == 'E' || e == 'e' || e == 'D' || e == 'd') {
        std::size_t look = 1;
        if (peek(look) == '+' || peek(look) == '-') ++look;
        if (is_digit(peek(look))) {
            is_float = true;
            advance(look);
            while (is_digit(peek())) advance();
        }
    }
    std::size_t digits_end = pos_;

    Suffix suffix = suffix_from_char(peek());
    if (suffix == Suffix::Integer || suffix == Suffix::Long || suffix == Suffix::Double ||
        suffix == Suffix::Single) {
        advance();
    } else {
        suffix = Suffix::None;
    }
    if (is_alpha(peek())) {
        return make_error(here(), "invalid character in numeric literal");
    }

    tok.text = src_.substr(start, pos_ - start);
    tok.suffix = suffix;
    std::string digits(src_.substr(start, digits_end - start));
    for (char& ch : digits) {
        if (ch == 'D' || ch == 'd') ch = 'E';
    }

    if (!is_float) {
        std::int64_t value = 0;
        bool overflow = false;
        for (char ch : digits) {
            int d = ch - '0';
            if (value > (std::numeric_limits<std::int64_t>::max() - d) / 10) {
                overflow = true;
                break;
            }
            value = value * 10 + d;
        }
        if (!overflow) {
            tok.kind = TokenKind::Integer;
            tok.int_value = value;
            return tok;
        }
        // Too large for an integer: becomes a double, as in QuickBASIC.
    }
    tok.kind = TokenKind::Float;
    tok.float_value = std::strtod(digits.c_str(), nullptr);
    if (!std::isfinite(tok.float_value)) return make_error(tok.loc, "overflow: the number is too large");
    return tok;
}

Result<Token> Lexer::lex_amp_number() {
    Token tok;
    tok.loc = here();
    std::size_t start = pos_;
    advance();  // '&'
    int base = 8;
    char c = peek();
    if (c == 'H' || c == 'h') {
        base = 16;
        advance();
    } else if (c == 'O' || c == 'o') {
        advance();
    } else if (!is_digit(c)) {
        return make_error(tok.loc, "unexpected character '&'");
    }

    std::uint64_t value = 0;
    std::size_t ndigits = 0;
    bool overflow = false;
    for (;;) {
        char d = peek();
        bool ok = base == 16 ? is_hex_digit(d) : (d >= '0' && d <= '7');
        if (!ok) break;
        if (value > (std::numeric_limits<std::uint64_t>::max() >> (base == 16 ? 4 : 3))) {
            overflow = true;
        }
        value = value * static_cast<std::uint64_t>(base) + static_cast<std::uint64_t>(digit_value(d));
        ++ndigits;
        advance();
    }
    if (ndigits == 0) {
        return make_error(tok.loc, base == 16 ? "expected hexadecimal digits after '&H'"
                                              : "expected octal digits after '&O'");
    }
    if (overflow) return make_error(tok.loc, "numeric literal out of range");
    if (is_digit(peek()) || is_alpha(peek())) {
        return make_error(here(), "invalid character in numeric literal");
    }

    Suffix suffix = suffix_from_char(peek());
    if (suffix == Suffix::Integer || suffix == Suffix::Long) {
        advance();
    } else {
        suffix = Suffix::None;
    }
    tok.kind = TokenKind::Integer;
    // Hex and octal literals denote bit patterns: &HFFFFFFFFFFFFFFFF is -1.
    tok.int_value = static_cast<std::int64_t>(value);
    tok.suffix = suffix;
    tok.text = src_.substr(start, pos_ - start);
    return tok;
}

Result<Token> Lexer::lex_identifier() {
    Token tok;
    tok.loc = here();
    std::size_t start = pos_;
    while (is_alpha(peek()) || is_digit(peek()) || peek() == '.' || peek() == '_') advance();
    tok.text = src_.substr(start, pos_ - start);
    tok.kind = TokenKind::Identifier;

    Suffix suffix = suffix_from_char(peek());
    if (suffix != Suffix::None) {
        advance();
        tok.suffix = suffix;
    }

    if (tok.suffix == Suffix::None) {
        if (iequals(tok.text, "REM")) {
            // A REM comment covers the rest of the line.
            Token comment = lex_rest_of_line(TokenKind::Comment, pos_);
            comment.loc = tok.loc;
            comment.text = src_.substr(start, pos_ - start);
            return comment;
        }
        if (iequals(tok.text, "DATA")) {
            Token data = lex_data(pos_);
            data.loc = tok.loc;
            data.text = tok.text;
            return data;
        }
    }
    return tok;
}

Result<Token> Lexer::lex_string() {
    Token tok;
    tok.loc = here();
    std::size_t start = pos_;
    advance();  // opening quote
    std::size_t body_start = pos_;
    while (!at_end() && peek() != '"' && !is_eol(peek())) advance();
    if (peek() != '"') return make_error(tok.loc, "unterminated string literal");
    tok.body = src_.substr(body_start, pos_ - body_start);
    advance();  // closing quote
    tok.kind = TokenKind::String;
    tok.text = src_.substr(start, pos_ - start);
    return tok;
}

Token Lexer::lex_rest_of_line(TokenKind kind, std::size_t body_start) {
    Token tok;
    tok.kind = kind;
    tok.loc = here();
    std::size_t start = pos_;
    while (!at_end() && !is_eol(peek())) advance();
    std::string_view body = src_.substr(body_start, pos_ - body_start);
    std::size_t first = body.find_first_not_of(" \t");
    std::size_t last = body.find_last_not_of(" \t");
    tok.body = first == std::string_view::npos ? std::string_view{} : body.substr(first, last - first + 1);
    tok.text = src_.substr(start, pos_ - start);
    return tok;
}

Token Lexer::lex_data(std::size_t body_start) {
    Token tok;
    tok.kind = TokenKind::DataText;
    while (is_blank(peek())) advance();
    body_start = pos_;
    bool quoted = false;
    while (!at_end() && !is_eol(peek())) {
        char c = peek();
        if (c == '"') quoted = !quoted;
        if (c == ':' && !quoted) break;
        advance();
    }
    std::string_view body = src_.substr(body_start, pos_ - body_start);
    std::size_t trim = body.find_last_not_of(" \t");
    tok.body = trim == std::string_view::npos ? std::string_view{} : body.substr(0, trim + 1);
    return tok;
}

}  // namespace pasic::lexer
