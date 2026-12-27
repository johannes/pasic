#pragma once
// Source locations, diagnostics, and the Result type used across the
// PHP-independent front end. Nothing here may depend on PHP or Zend.

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pasic {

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

#define PASIC_CONCAT_INNER(a, b) a##b
#define PASIC_CONCAT(a, b) PASIC_CONCAT_INNER(a, b)

// PASIC_TRY(auto x, expr): evaluates a Result-returning expression, returns the
// error from the enclosing function on failure, else binds the value to `x`.
#define PASIC_TRY(decl, expr)                                                  \
    auto PASIC_CONCAT(pasic_try_, __LINE__) = (expr);                          \
    if (!PASIC_CONCAT(pasic_try_, __LINE__))                                   \
        return std::unexpected(std::move(PASIC_CONCAT(pasic_try_, __LINE__).error())); \
    decl = std::move(*PASIC_CONCAT(pasic_try_, __LINE__))

// PASIC_CHECK(expr): like PASIC_TRY for Result<void>.
#define PASIC_CHECK(expr)                                                      \
    do {                                                                       \
        auto pasic_check_ = (expr);                                            \
        if (!pasic_check_) return std::unexpected(std::move(pasic_check_.error())); \
    } while (0)
