#pragma once
// Error-propagation macros for Result (pasic.common). Macros cannot be
// exported from a module, so they live in this header. Users need
// std::unexpected and std::move (import std).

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
