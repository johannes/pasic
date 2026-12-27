
module;
export module pasic.lexer:token;

import std;

export import pasic.common;

export namespace pasic::lexer {

enum class TokenKind : std::uint8_t {
    Eof,
    Newline,
    Identifier,  // text = name without suffix; suffix in Token::suffix
    Integer,     // int_value
    Float,       // float_value
    String,      // body = contents without quotes
    Comment,     // REM or ' ; body = comment text
    DataText,    // DATA ; body = raw text up to end of statement
    Plus,
    Minus,
    Star,
    Slash,
    Backslash,
    Caret,
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    LParen,
    RParen,
    Comma,
    Semicolon,
    Colon,
    Hash,
    Dot,  // member access after ')': a(1).Field
};

// Type suffix as written in the source. Mapping to PASIC types happens in
// semantic analysis (section 5 of DESIGN.md).
enum class Suffix : std::uint8_t {
    None,
    String,   // $
    Integer,  // %
    Long,     // &  (alias of %)
    Double,   // #
    Single,   // !  (alias of #)
    Opaque,   // @
};

std::string_view suffix_text(Suffix s);
std::string_view token_kind_name(TokenKind k);

struct Token {
    TokenKind kind = TokenKind::Eof;
    std::string_view text;   // source text of the token (identifier name without suffix)
    std::string_view body;   // String/Comment/DataText payload
    SourceLocation loc;
    Suffix suffix = Suffix::None;
    bool line_start = false;  // first token on a physical line (after continuation joining)
    std::int64_t int_value = 0;
    double float_value = 0.0;

    bool is(TokenKind k) const { return kind == k; }
    // True if this is an identifier spelled `kw` (case-insensitive) without suffix.
    bool is_keyword(std::string_view kw) const;
};

}  // namespace pasic::lexer
