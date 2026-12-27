#include "runtime/runtime.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace pasic::runtime {

std::string format_integer(std::int64_t v) {
    if (v < 0) return std::to_string(v);
    return " " + std::to_string(v);
}

std::string format_double(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-Inf" : " Inf";
    if (v == 0) return " 0";  // also -0

    char buf[40];
    std::snprintf(buf, sizeof buf, "%.16g", v);
    std::string s = buf;

    std::string sign = " ";
    if (s[0] == '-') {
        sign = "-";
        s.erase(0, 1);
    }
    // 0.5 -> .5
    if (s.size() > 1 && s[0] == '0' && s[1] == '.') s.erase(0, 1);
    // 1e+20 -> 1D+20 (double-precision exponent letter)
    if (auto e = s.find('e'); e != std::string::npos) s[e] = 'D';
    return sign + s;
}

std::optional<std::int64_t> cint(double v) {
    if (std::isnan(v)) return std::nullopt;
    double r = std::nearbyint(v);  // default rounding mode: half to even
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return std::nullopt;
    return static_cast<std::int64_t>(r);
}

void PrintState::write(OutputSink& out, std::string_view s) {
    out.write(s);
    std::size_t nl = s.rfind('\n');
    column_ = nl == std::string_view::npos ? column_ + s.size() : s.size() - nl - 1;
}

void PrintState::print_string(OutputSink& out, std::string_view s) { write(out, s); }

void PrintState::print_integer(OutputSink& out, std::int64_t v) { write(out, format_integer(v) + " "); }

void PrintState::print_double(OutputSink& out, double v) { write(out, format_double(v) + " "); }

void PrintState::zone(OutputSink& out) {
    std::size_t next = (column_ / kZoneWidth + 1) * kZoneWidth;
    write(out, std::string(next - column_, ' '));
}

void PrintState::newline(OutputSink& out) { write(out, "\n"); }

}  // namespace pasic::runtime
