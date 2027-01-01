module;
#include <stdint.h>
module pasic.runtime;

import std;

import :core;

namespace pasic::runtime {

void raise(int code, std::string detail) { throw BasicError{code, std::move(detail)}; }

std::string_view error_message(int code) {
    switch (code) {
        case 1: return "NEXT without FOR";
        case 2: return "Syntax error";
        case 3: return "RETURN without GOSUB";
        case 4: return "Out of DATA";
        case 5: return "Illegal function call";
        case 6: return "Overflow";
        case 7: return "Out of memory";
        case 8: return "Label not defined";
        case 9: return "Subscript out of range";
        case 10: return "Duplicate definition";
        case 11: return "Division by zero";
        case 12: return "Illegal in direct mode";
        case 13: return "Type mismatch";
        case 14: return "Out of string space";
        case 16: return "String formula too complex";
        case 17: return "Cannot continue";
        case 18: return "Function not defined";
        case 19: return "No RESUME";
        case 20: return "RESUME without error";
        case 24: return "Device timeout";
        case 25: return "Device fault";
        case 26: return "FOR without NEXT";
        case 27: return "Out of paper";
        case 29: return "WHILE without WEND";
        case 30: return "WEND without WHILE";
        case 33: return "Duplicate label";
        case 35: return "Subprogram not defined";
        case 37: return "Argument-count mismatch";
        case 38: return "Array not defined";
        case 40: return "Variable required";
        case 50: return "FIELD overflow";
        case 51: return "Internal error";
        case 52: return "Bad file name or number";
        case 53: return "File not found";
        case 54: return "Bad file mode";
        case 55: return "File already open";
        case 56: return "FIELD statement active";
        case 57: return "Device I/O error";
        case 58: return "File already exists";
        case 59: return "Bad record length";
        case 61: return "Disk full";
        case 62: return "Input past end of file";
        case 63: return "Bad record number";
        case 64: return "Bad file name";
        case 67: return "Too many files";
        case 68: return "Device unavailable";
        case 69: return "Communication-buffer overflow";
        case 70: return "Permission denied";
        case 71: return "Disk not ready";
        case 72: return "Disk-media error";
        case 73: return "Advanced feature unavailable";
        case 74: return "Rename across disks";
        case 75: return "Path/File access error";
        case 76: return "Path not found";
        case 255: return "PHP exception";
        default: return "Unprintable error";
    }
}

// ------------------------------------------------------------ numbers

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

std::string format_single(double v) {
    if (std::isnan(v)) return "NaN";
    if (std::isinf(v)) return v < 0 ? "-Inf" : " Inf";
    if (v == 0) return " 0";
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.7g", static_cast<double>(static_cast<float>(v)));
    std::string s = buf;
    std::string sign = " ";
    if (s[0] == '-') {
        sign = "-";
        s.erase(0, 1);
    }
    if (s.size() > 1 && s[0] == '0' && s[1] == '.') s.erase(0, 1);
    if (auto e = s.find('e'); e != std::string::npos) s[e] = 'E';
    return sign + s;
}

std::int64_t narrow_int(std::int64_t v, int bits) {
    std::int64_t limit = bits == 16 ? 32767 : 2147483647;
    if (v > limit || v < -limit - 1) raise(6);
    return v;
}

double narrow_float(double v, bool single) {
    if (!std::isfinite(v)) raise(6);
    if (!single) return v;
    if (std::fabs(v) > static_cast<double>(std::numeric_limits<float>::max())) raise(6);
    return static_cast<double>(static_cast<float>(v));
}

std::optional<std::int64_t> cint(double v) {
    if (std::isnan(v)) return std::nullopt;
    double r = std::nearbyint(v);  // default rounding mode: half to even
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return std::nullopt;
    return static_cast<std::int64_t>(r);
}

namespace {

bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

// Parses a number at the start of `s` (blanks already removed). Returns the
// value and the number of characters used.
std::pair<double, std::size_t> parse_prefix(std::string_view s) {
    std::size_t i = 0;
    if (s.size() >= 2 && s[0] == '&') {
        char base = static_cast<char>(s[1] | 0x20);
        int radix = base == 'h' ? 16 : base == 'o' ? 8 : base == 'b' ? 2 : 0;
        std::size_t start = 2;
        if (radix == 0 && s[1] >= '0' && s[1] <= '7') {
            radix = 8;
            start = 1;
        }
        if (radix) {
            std::uint64_t v = 0;
            i = start;
            for (; i < s.size(); ++i) {
                char c = static_cast<char>(s[i] | 0x20);
                int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
                if (d >= radix) break;
                v = v * static_cast<unsigned>(radix) + static_cast<unsigned>(d);
            }
            // QuickBASIC hex constants are 16-bit when they fit: &HFFFF = -1.
            std::int64_t r = static_cast<std::int64_t>(v);
            if (v <= 0xFFFF && v >= 0x8000) r = static_cast<std::int64_t>(v) - 0x10000;
            return {static_cast<double>(r), i};
        }
        return {0.0, 0};
    }
    std::string text;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) text += s[i++];
    bool digits = false;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        text += s[i++];
        digits = true;
    }
    if (i < s.size() && s[i] == '.') {
        text += s[i++];
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            text += s[i++];
            digits = true;
        }
    }
    if (!digits) return {0.0, 0};
    if (i < s.size() && (s[i] == 'e' || s[i] == 'E' || s[i] == 'd' || s[i] == 'D')) {
        std::size_t j = i + 1;
        std::string exp = "e";
        if (j < s.size() && (s[j] == '+' || s[j] == '-')) exp += s[j++];
        bool exp_digits = false;
        while (j < s.size() && s[j] >= '0' && s[j] <= '9') {
            exp += s[j++];
            exp_digits = true;
        }
        if (exp_digits) {
            text += exp;
            i = j;
        }
    }
    // Type suffixes are allowed after a number.
    if (i < s.size() && (s[i] == '#' || s[i] == '!' || s[i] == '%' || s[i] == '&')) ++i;
    return {std::strtod(text.c_str(), nullptr), i};
}

}  // namespace

double val(std::string_view s) {
    std::string compact;
    for (char c : s) {
        if (!is_blank(c)) compact += c;
    }
    return parse_prefix(compact).first;
}

std::optional<double> parse_number(std::string_view s) {
    while (!s.empty() && is_blank(s.front())) s.remove_prefix(1);
    while (!s.empty() && is_blank(s.back())) s.remove_suffix(1);
    if (s.empty()) return 0.0;
    auto [v, used] = parse_prefix(s);
    if (used != s.size()) return std::nullopt;
    return v;
}

std::string hex(std::int64_t v) {
    auto u = static_cast<std::uint64_t>(v);
    if (v < 0 && v >= -32768) u &= 0xFFFF;
    return std::format("{:X}", u);
}

std::string oct(std::int64_t v) {
    auto u = static_cast<std::uint64_t>(v);
    if (v < 0 && v >= -32768) u &= 0xFFFF;
    return std::format("{:o}", u);
}

std::string mid(std::string_view s, std::int64_t start, std::int64_t length) {
    if (start < 1 || length < -1) raise(5);
    auto from = static_cast<std::size_t>(start - 1);
    if (from >= s.size()) return {};
    return std::string(s.substr(from, length < 0 ? std::string_view::npos : static_cast<std::size_t>(length)));
}

std::int64_t instr(std::int64_t start, std::string_view s, std::string_view find) {
    if (start < 1) raise(5);
    auto from = static_cast<std::size_t>(start - 1);
    if (from > s.size()) return 0;
    if (find.empty()) return start;
    std::size_t pos = s.find(find, from);
    return pos == std::string_view::npos ? 0 : static_cast<std::int64_t>(pos + 1);
}

std::string ucase(std::string_view s) {
    std::string r(s);
    for (char& c : r) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    }
    return r;
}

std::string lcase(std::string_view s) {
    std::string r(s);
    for (char& c : r) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return r;
}

std::string ltrim(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size() && s[i] == ' ') ++i;
    return std::string(s.substr(i));
}

std::string rtrim(std::string_view s) {
    std::size_t n = s.size();
    while (n > 0 && s[n - 1] == ' ') --n;
    return std::string(s.substr(0, n));
}

std::string fixstr(std::string_view s, std::int64_t n) {
    std::string r(s.substr(0, static_cast<std::size_t>(n)));
    r.resize(static_cast<std::size_t>(n), ' ');
    return r;
}

namespace {

template <class T>
std::string to_bytes(T v) {
    std::string s(sizeof v, '\0');
    std::memcpy(s.data(), &v, sizeof v);
    if constexpr (std::endian::native == std::endian::big) std::ranges::reverse(s);
    return s;
}

template <class T>
T from_bytes(std::string_view s) {
    if (s.size() < sizeof(T)) raise(5);
    std::string b(s.substr(0, sizeof(T)));
    if constexpr (std::endian::native == std::endian::big) std::ranges::reverse(b);
    T v;
    std::memcpy(&v, b.data(), sizeof v);
    return v;
}

}  // namespace

std::string mkd(double v) { return to_bytes(v); }
double cvd(std::string_view s) { return from_bytes<double>(s); }
std::string mks(double v) { return to_bytes(static_cast<float>(v)); }
double cvs(std::string_view s) { return from_bytes<float>(s); }

std::string varptr_string(std::string_view s) {
    std::string out("\0$", 2);
    auto n = static_cast<std::uint32_t>(s.size());
    for (int i = 0; i < 4; ++i) out += static_cast<char>((n >> (8 * i)) & 0xFF);
    out += s;
    return out;
}

std::string varptr_number(double v) {
    std::string out("\0#", 2);
    auto bits = std::bit_cast<std::uint64_t>(v);
    for (int i = 0; i < 8; ++i) out += static_cast<char>((bits >> (8 * i)) & 0xFF);
    return out;
}

std::string expand_varptr(std::string_view commands, bool integers) {
    if (commands.find('\0') == std::string_view::npos) return std::string(commands);
    std::string out;
    std::size_t i = 0;
    auto byte = [&](std::size_t k) { return static_cast<std::uint64_t>(static_cast<unsigned char>(commands[k])); };
    while (i < commands.size()) {
        char c = commands[i];
        std::size_t j = i + 1;
        while (j < commands.size() && (commands[j] == ' ' || commands[j] == '\t')) ++j;
        bool marked = j + 1 < commands.size() && commands[j] == '\0';
        if ((c == 'X' || c == 'x') && marked && commands[j + 1] == '$' && j + 6 <= commands.size()) {
            std::uint64_t n = byte(j + 2) | byte(j + 3) << 8 | byte(j + 4) << 16 | byte(j + 5) << 24;
            if (j + 6 + n > commands.size()) raise(5);
            out += expand_varptr(commands.substr(j + 6, n), integers);
            out += ';';
            i = j + 6 + n;
            continue;
        }
        if (c == '=' && marked && commands[j + 1] == '#' && j + 10 <= commands.size()) {
            std::uint64_t bits = 0;
            for (std::size_t k = 0; k < 8; ++k) bits |= byte(j + 2 + k) << (8 * k);
            double v = std::bit_cast<double>(bits);
            if (!std::isfinite(v)) raise(5);
            out += integers || v == std::floor(v) ? std::to_string(static_cast<long long>(std::llround(v)))
                                                  : std::format("{}", v);
            i = j + 10;
            continue;
        }
        if (c == '\0') raise(5);  // VARPTR$ without X or =, or the wrong kind
        out += c;
        ++i;
    }
    return out;
}

// MBF: an exponent byte (bias 129 for 1.mantissa, 0 for zero), then the
// sign bit above the mantissa, which has an implied leading 1 as IEEE's.
std::string mksmbf(double v) {
    auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(v));
    if (std::isinf(static_cast<float>(v)) || std::isnan(v)) raise(6);
    std::uint32_t exponent = (bits >> 23) & 0xFF;
    std::string out(4, '\0');
    if (exponent == 0) return out;  // zero (and denormals, too small for MBF)
    std::uint32_t mbf_exponent = exponent + 2;
    if (mbf_exponent > 255) raise(6);
    std::uint32_t mantissa = bits & 0x7FFFFF;
    out[0] = static_cast<char>(mantissa & 0xFF);
    out[1] = static_cast<char>((mantissa >> 8) & 0xFF);
    out[2] = static_cast<char>(((mantissa >> 16) & 0x7F) | ((bits >> 24) & 0x80));
    out[3] = static_cast<char>(mbf_exponent);
    return out;
}

double cvsmbf(std::string_view s) {
    if (s.size() < 4) raise(5);
    auto b = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])); };
    std::uint32_t exponent = b(3);
    if (exponent == 0) return 0.0;
    double mantissa = 1.0 + static_cast<double>(b(0) | (b(1) << 8) | ((b(2) & 0x7F) << 16)) / 8388608.0;
    double v = std::ldexp(mantissa, static_cast<int>(exponent) - 129);
    return (b(2) & 0x80) ? -v : v;
}

std::string mkdmbf(double v) {
    if (std::isinf(v) || std::isnan(v)) raise(6);
    auto bits = std::bit_cast<std::uint64_t>(v);
    auto exponent = static_cast<std::int64_t>((bits >> 52) & 0x7FF);
    std::string out(8, '\0');
    if (exponent == 0) return out;
    std::int64_t mbf_exponent = exponent - 1023 + 129;
    if (mbf_exponent <= 0) return out;  // too small: zero
    if (mbf_exponent > 255) raise(6);
    std::uint64_t mantissa = (bits & 0xFFFFFFFFFFFFFull) << 3;  // 52 bits into MBF's 55
    for (int i = 0; i < 6; ++i) out[static_cast<std::size_t>(i)] = static_cast<char>((mantissa >> (8 * i)) & 0xFF);
    out[6] = static_cast<char>(((mantissa >> 48) & 0x7F) | ((bits >> 56) & 0x80));
    out[7] = static_cast<char>(mbf_exponent);
    return out;
}

double cvdmbf(std::string_view s) {
    if (s.size() < 8) raise(5);
    auto b = [&](std::size_t i) { return static_cast<std::uint64_t>(static_cast<unsigned char>(s[i])); };
    std::uint64_t exponent = b(7);
    if (exponent == 0) return 0.0;
    std::uint64_t mantissa = 0;
    for (std::size_t i = 0; i < 6; ++i) mantissa |= b(i) << (8 * i);
    mantissa |= (b(6) & 0x7F) << 48;
    double v = std::ldexp(1.0 + static_cast<double>(mantissa) / 36028797018963968.0, static_cast<int>(exponent) - 129);
    return (b(6) & 0x80) ? -v : v;
}

std::string mki(std::int64_t v) {
    if (v < -32768 || v > 32767) raise(6);
    return to_bytes(static_cast<std::int16_t>(v));
}
std::int64_t cvi(std::string_view s) { return from_bytes<std::int16_t>(s); }

std::string mkl(std::int64_t v) {
    if (v < INT32_MIN || v > INT32_MAX) raise(6);
    return to_bytes(static_cast<std::int32_t>(v));
}
std::int64_t cvl(std::string_view s) { return from_bytes<std::int32_t>(s); }

// --------------------------------------------------------------- PRINT

void StreamOutput::write(std::string_view s) {
    if (wrap_ && width_ > 0) {
        std::string out;
        for (char c : s) {
            if (c == '\n' || c == '\r') {
                out += c;
                column_ = 0;
                continue;
            }
            if (column_ >= width_) {
                out += '\n';
                column_ = 0;
            }
            out += c;
            ++column_;
        }
        if (sink_) sink_->write(out);
        return;
    }
    if (sink_) sink_->write(s);
    std::size_t nl = s.find_last_of("\n\r");
    column_ = nl == std::string_view::npos ? column_ + s.size() : s.size() - nl - 1;
}

namespace print {

namespace {
// QuickBASIC moves a number that does not fit on the line to the next one.
void fit(TextOutput& out, std::size_t length) {
    std::size_t w = out.width();
    if (w && out.column() > 0 && out.column() + length > w) newline(out);
}
}  // namespace

void string(TextOutput& out, std::string_view s) { out.write(s); }

void integer(TextOutput& out, std::int64_t v) {
    std::string s = format_integer(v) + " ";
    fit(out, s.size());
    out.write(s);
}

void number(TextOutput& out, double v, bool single) {
    std::string s = (single ? format_single(v) : format_double(v)) + " ";
    fit(out, s.size());
    out.write(s);
}

void zone(TextOutput& out) {
    std::size_t col = out.column();
    std::size_t next = (col / kZoneWidth + 1) * kZoneWidth;
    std::size_t w = out.width();
    if (w && next + kZoneWidth > w) {
        newline(out);
        return;
    }
    out.write(std::string(next - col, ' '));
}

void tab(TextOutput& out, std::int64_t column) {
    std::size_t w = out.width();
    if (column < 1) column = 1;
    if (w && static_cast<std::size_t>(column) > w) column = static_cast<std::int64_t>((static_cast<std::size_t>(column) - 1) % w + 1);
    auto target = static_cast<std::size_t>(column - 1);
    if (out.column() > target) newline(out);
    out.write(std::string(target - out.column(), ' '));
}

void spc(TextOutput& out, std::int64_t n) {
    if (n <= 0) return;
    std::size_t w = out.width();
    if (w) n %= static_cast<std::int64_t>(w);
    out.write(std::string(static_cast<std::size_t>(n), ' '));
}

void newline(TextOutput& out) { out.write("\n"); }

}  // namespace print

// ---------------------------------------------------------- PRINT USING

namespace {

bool starts_numeric_field(std::string_view f, std::size_t i) {
    auto at = [&](std::size_t k) { return k < f.size() ? f[k] : '\0'; };
    char c = at(i);
    if (c == '#') return true;
    if (c == '.' && at(i + 1) == '#') return true;
    if (c == '+') return starts_numeric_field(f, i + 1) && at(i + 1) != '+';
    if (c == '$' && at(i + 1) == '$') return true;
    if (c == '*' && at(i + 1) == '*') return true;
    return false;
}

bool starts_string_field(std::string_view f, std::size_t i) {
    char c = f[i];
    if (c == '!' || c == '&') return true;
    if (c == '\\') {
        for (std::size_t k = i + 1; k < f.size(); ++k) {
            if (f[k] == '\\') return true;
            if (f[k] != ' ') return false;
        }
    }
    return false;
}

std::string group_thousands(std::string digits) {
    std::string out;
    int n = 0;
    for (std::size_t i = digits.size(); i-- > 0;) {
        if (n && n % 3 == 0) out.insert(out.begin(), ',');
        out.insert(out.begin(), digits[i]);
        ++n;
    }
    return out;
}

struct NumericField {
    bool sign_lead = false;
    bool sign_trail_plus = false;
    bool sign_trail_minus = false;
    bool star = false;
    bool dollar = false;
    bool commas = false;
    bool point = false;
    int int_positions = 0;  // positions before the point (including $, * fill)
    int decimals = 0;
    int exponent = 0;  // number of '^'
    std::size_t width = 0;
};

NumericField parse_numeric(std::string_view f, std::size_t& i) {
    NumericField nf;
    std::size_t start = i;
    auto at = [&](std::size_t k) { return k < f.size() ? f[k] : '\0'; };
    if (at(i) == '+') {
        nf.sign_lead = true;
        ++i;
    }
    if (at(i) == '*' && at(i + 1) == '*') {
        nf.star = true;
        nf.int_positions += 2;
        i += 2;
        if (at(i) == '$') {
            nf.dollar = true;
            nf.int_positions += 1;
            ++i;
        }
    } else if (at(i) == '$' && at(i + 1) == '$') {
        nf.dollar = true;
        nf.int_positions += 2;
        i += 2;
    }
    while (at(i) == '#' || at(i) == ',') {
        if (at(i) == ',') nf.commas = true;
        ++nf.int_positions;
        ++i;
    }
    if (at(i) == '.') {
        nf.point = true;
        ++i;
        while (at(i) == '#') {
            ++nf.decimals;
            ++i;
        }
    }
    if (f.substr(i, 4) == "^^^^") {
        nf.exponent = f.substr(i, 5) == "^^^^^" ? 5 : 4;
        i += static_cast<std::size_t>(nf.exponent);
    }
    if (!nf.sign_lead) {
        if (at(i) == '+') {
            nf.sign_trail_plus = true;
            ++i;
        } else if (at(i) == '-') {
            nf.sign_trail_minus = true;
            ++i;
        }
    }
    nf.width = i - start;
    return nf;
}

std::string format_numeric(const NumericField& nf, double v) {
    bool negative = v < 0;
    double a = std::fabs(v);
    std::string body;
    if (nf.exponent) {
        int digits = nf.int_positions - (nf.sign_lead || nf.sign_trail_minus || nf.sign_trail_plus ? 0 : 1);
        if (digits < 0) digits = 0;
        int exp = 0;
        if (a != 0) {
            exp = static_cast<int>(std::floor(std::log10(a))) - (digits - 1);
            if (digits == 0) exp = static_cast<int>(std::floor(std::log10(a))) + 1;
        }
        double mant = a / std::pow(10.0, exp);
        std::string m = std::format("{:.{}f}", mant, nf.decimals);
        if (digits == 0 && m.size() > 1 && m[0] == '0') m.erase(0, 1);
        int exp_digits = nf.exponent - 2;
        body = m + std::format("E{}{:0{}}", exp < 0 ? '-' : '+', std::abs(exp), exp_digits);
    } else {
        // PRINT USING rounds half away from zero (2.25 -> 2.3 with one decimal).
        double scale = std::pow(10.0, nf.decimals);
        double rounded = std::round(a * scale * (1 + 4 * std::numeric_limits<double>::epsilon())) / scale;
        std::string s = std::format("{:.{}f}", rounded, nf.decimals);
        std::string int_part = s.substr(0, s.find('.'));
        std::string frac = nf.decimals ? s.substr(s.find('.') + 1) : "";
        if (int_part == "0" && nf.int_positions - (nf.dollar ? 1 : 0) - (negative && !nf.sign_lead && !nf.sign_trail_minus && !nf.sign_trail_plus ? 1 : 0) <= 0) {
            int_part.clear();
        }
        if (nf.commas) int_part = group_thousands(int_part);
        body = int_part;
        if (nf.point) body += "." + frac;
        if (negative && std::stod(s) == 0) negative = false;
    }
    std::string prefix;
    if (nf.sign_lead) prefix = negative ? "-" : "+";
    else if (negative && !nf.sign_trail_minus && !nf.sign_trail_plus) prefix = "-";
    if (nf.dollar) prefix += "$";
    std::string text = prefix + body;
    std::string suffix;
    if (nf.sign_trail_plus) suffix = negative ? "-" : "+";
    if (nf.sign_trail_minus) suffix = negative ? "-" : " ";
    std::size_t room = nf.width - suffix.size();
    if (text.size() > room) return "%" + text + suffix;
    return std::string(room - text.size(), nf.star ? '*' : ' ') + text + suffix;
}

}  // namespace

void UsingFormatter::begin(std::string format) {
    format_ = std::move(format);
    pos_ = 0;
    any_field_ = false;
}

std::string UsingFormatter::literal() {
    std::string out;
    int wraps = 0;
    for (;;) {
        if (pos_ >= format_.size()) {
            // A format without fields cannot take items.
            if (++wraps > 1 || format_.empty()) raise(5);
            pos_ = 0;
            continue;
        }
        if (starts_numeric_field(format_, pos_) || starts_string_field(format_, pos_)) return out;
        if (format_[pos_] == '_' && pos_ + 1 < format_.size()) {
            out += format_[pos_ + 1];
            pos_ += 2;
            continue;
        }
        out += format_[pos_++];
    }
}

bool UsingFormatter::next_field_is_string() const {
    std::size_t p = pos_;
    int wraps = 0;
    for (;;) {
        if (p >= format_.size()) {
            if (++wraps > 1 || format_.empty()) return false;
            p = 0;
            continue;
        }
        if (starts_numeric_field(format_, p)) return false;
        if (starts_string_field(format_, p)) return true;
        p += format_[p] == '_' && p + 1 < format_.size() ? 2 : 1;
    }
}

std::string UsingFormatter::number(double v) {
    std::string out = literal();
    if (!starts_numeric_field(format_, pos_)) raise(13);
    any_field_ = true;
    NumericField nf = parse_numeric(format_, pos_);
    return out + format_numeric(nf, v);
}

std::string UsingFormatter::string(std::string_view s) {
    std::string out = literal();
    if (!starts_string_field(format_, pos_)) raise(13);
    any_field_ = true;
    char c = format_[pos_];
    if (c == '!') {
        ++pos_;
        return out + (s.empty() ? std::string(" ") : std::string(1, s[0]));
    }
    if (c == '&') {
        ++pos_;
        return out + std::string(s);
    }
    std::size_t close = format_.find('\\', pos_ + 1);
    std::size_t width = close - pos_ + 1;
    pos_ = close + 1;
    return out + fixstr(s, static_cast<std::int64_t>(width));
}

std::string UsingFormatter::end() {
    std::string out;
    while (pos_ < format_.size() && !starts_numeric_field(format_, pos_) && !starts_string_field(format_, pos_)) {
        if (format_[pos_] == '_' && pos_ + 1 < format_.size()) {
            out += format_[pos_ + 1];
            pos_ += 2;
            continue;
        }
        out += format_[pos_++];
    }
    return out;
}

// --------------------------------------------------------------- WRITE

std::string write_string(std::string_view s) { return "\"" + std::string(s) + "\""; }

std::string write_number(double v, bool single) {
    std::string s = single ? format_single(v) : format_double(v);
    if (!s.empty() && s[0] == ' ') s.erase(0, 1);
    return s;
}

// ---------------------------------------------------------------- DATA

void DataReader::load(std::string_view encoded) {
    items_.clear();
    pos_ = 0;
    std::size_t i = 0;
    while (i < encoded.size()) {
        bool quoted = encoded[i] == 'S';
        std::size_t end = encoded.find('\0', i + 1);
        items_.push_back(Item{quoted, std::string(encoded.substr(i + 1, end - i - 1))});
        i = end + 1;
    }
}

void DataReader::restore(std::int64_t index) { pos_ = static_cast<std::size_t>(index); }

const DataReader::Item& DataReader::next() {
    if (pos_ >= items_.size()) raise(4);
    return items_[pos_++];
}

double DataReader::read_number() {
    const Item& item = next();
    if (item.quoted) raise(13);
    auto v = parse_number(item.text);
    if (!v) raise(2);
    return *v;
}

std::string DataReader::read_string() { return next().text; }

// --------------------------------------------------------------- INPUT

std::string mid_assign(std::string s, std::int64_t start, std::int64_t length, std::string_view replacement) {
    if (start < 1 || start > static_cast<std::int64_t>(s.size()) || length < -1) raise(5);
    auto from = static_cast<std::size_t>(start - 1);
    std::size_t n = std::min(replacement.size(), s.size() - from);
    if (length >= 0) n = std::min(n, static_cast<std::size_t>(length));
    s.replace(from, n, replacement.substr(0, n));
    return s;
}

bool input_line_matches(std::string_view line, std::string_view signature) {
    InputFields fields{std::string(line)};
    for (char kind : signature) {
        auto f = fields.next_string();
        if (!f) return false;
        if (kind == 'n' && !parse_number(*f)) return false;
    }
    return fields.done();
}

std::optional<std::string> InputFields::next_string() {
    if (pos_ > line_.size()) return std::nullopt;
    auto peek = [&]() -> int { return pos_ < line_.size() ? static_cast<unsigned char>(line_[pos_]) : -1; };
    auto get = [&]() -> int { return pos_ < line_.size() ? static_cast<unsigned char>(line_[pos_++]) : -1; };
    std::size_t before = pos_;
    auto r = read_input_field(peek, get, false);
    if (!r) {
        if (before == 0 || (before <= line_.size() && line_[before - 1] == ',')) {
            pos_ = line_.size() + 1;
            return std::string();
        }
        return std::nullopt;
    }
    return r;
}


}  // namespace pasic::runtime
