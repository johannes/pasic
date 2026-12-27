#pragma once
// PASIC runtime library (DESIGN.md sections 2 and 20.1): backend-independent
// implementations of PASIC semantics. It reaches the environment only
// through host interfaces such as OutputSink; it never uses PHP APIs.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pasic::runtime {

// QuickBASIC number formatting as used by PRINT and STR$: a leading space
// for non-negative numbers, '-' for negative ones, no leading zero before
// the decimal point (.5), up to 16 significant digits, 'D' exponents.
std::string format_integer(std::int64_t v);
std::string format_double(double v);

// CINT: round half to even; nullopt on overflow (QuickBASIC error 6).
std::optional<std::int64_t> cint(double v);

// Host output stream (section 20.1).
class OutputSink {
public:
    virtual ~OutputSink() = default;
    virtual void write(std::string_view bytes) = 0;
};

// PRINT semantics: print zones and the output column (for ',', TAB, SPC).
class PrintState {
public:
    static constexpr std::size_t kZoneWidth = 14;

    void print_string(OutputSink& out, std::string_view s);
    // Numbers are followed by a space, as in QuickBASIC.
    void print_integer(OutputSink& out, std::int64_t v);
    void print_double(OutputSink& out, double v);
    void zone(OutputSink& out);
    void newline(OutputSink& out);

    std::size_t column() const { return column_; }
    void reset() { column_ = 0; }

private:
    void write(OutputSink& out, std::string_view s);
    std::size_t column_ = 0;  // 0-based
};

}  // namespace pasic::runtime
