// Source locations, diagnostics, and the Result type used across the
// PHP-independent front end. Nothing here may depend on PHP or Zend.

module;
export module pasic.common;

import std;

export namespace pasic {

struct SourceLocation {
    std::uint32_t line = 0;    // 1-based
    std::uint32_t column = 0;  // 1-based, in bytes
};

struct Diagnostic {
    SourceLocation loc;
    std::string message;
    // Set when the diagnostic was already recorded and the error is only
    // being propagated to unwind enclosing constructs.
    bool reported = false;
};

template <class T>
using Result = std::expected<T, Diagnostic>;

inline std::unexpected<Diagnostic> make_error(SourceLocation loc, std::string message) {
    return std::unexpected(Diagnostic{loc, std::move(message)});
}

// Formats a diagnostic as "file:line:col: error: message".
std::string format_diagnostic(std::string_view file, const Diagnostic& d);

// Case-insensitive ASCII comparison. PASIC keywords and names are ASCII.
bool iequals(std::string_view a, std::string_view b);
std::string to_upper(std::string_view s);

}  // namespace pasic
