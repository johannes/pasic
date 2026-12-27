module;
module pasic.common;

import std;

namespace pasic {

std::string format_diagnostic(std::string_view file, const Diagnostic& d) {
    return std::format("{}:{}:{}: error: {}", d.file.empty() ? file : std::string_view(d.file), d.loc.line, d.loc.column,
                       d.message);
}

static char ascii_upper(char c) {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_upper(a[i]) != ascii_upper(b[i])) return false;
    }
    return true;
}

std::string to_upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = ascii_upper(c);
    return out;
}

}  // namespace pasic
