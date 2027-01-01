// PASIC runtime library (DESIGN.md sections 2 and 20.1): backend-independent
// implementations of PASIC semantics. It reaches the environment only
// through host interfaces such as OutputSink; it never uses PHP APIs.
//
// Runtime errors are reported by throwing BasicError; hosts translate it
// into their own error mechanism (PasicError in PHP).

module;
export module pasic.runtime:core;

import std;

export namespace pasic::runtime {

// A QuickBASIC runtime error (ERR number).
struct BasicError {
    int code;
    std::string detail;  // optional, appended to the standard message
};

[[noreturn]] void raise(int code, std::string detail = {});
// Standard QuickBASIC message for an error number ("Division by zero").
std::string_view error_message(int code);

// QuickBASIC number formatting as used by PRINT and STR$: a leading space
// for non-negative numbers, '-' for negative ones, no leading zero before
// the decimal point (.5), up to 16 significant digits, 'D' exponents.
std::string format_integer(std::int64_t v);
std::string format_double(double v);
// A SINGLE as QuickBASIC prints it: up to 7 digits, exponent letter E.
std::string format_single(double v);
// OPTION TYPES QB: the value in `bits` (16 or 32) bits, else error 6.
std::int64_t narrow_int(std::int64_t v, int bits);
// OPTION TYPES QB: rounded to a SINGLE (32-bit float) when `single`;
// error 6 when it does not fit (or is not finite).
double narrow_float(double v, bool single);

// CINT: round half to even; nullopt on overflow (QuickBASIC error 6).
std::optional<std::int64_t> cint(double v);

// VAL: leading blanks skipped, blanks inside ignored, &H/&O prefixes,
// D or E exponents; stops at the first invalid character.
double val(std::string_view s);
// Strict parse of an unquoted DATA item or INPUT field; nullopt if the
// whole text is not a number.
std::optional<double> parse_number(std::string_view s);

std::string hex(std::int64_t v);
std::string oct(std::int64_t v);
std::string mid(std::string_view s, std::int64_t start, std::int64_t length);  // length -1: rest
// MID$(s, start[, length]) = replacement: overwrites in place, never changes
// the length of s. length -1: as many as the replacement has.
std::string mid_assign(std::string s, std::int64_t start, std::int64_t length, std::string_view replacement);
std::int64_t instr(std::int64_t start, std::string_view s, std::string_view find);
std::string ucase(std::string_view s);
std::string lcase(std::string_view s);
std::string ltrim(std::string_view s);
std::string rtrim(std::string_view s);
// Pads with spaces or truncates to n bytes (fixed-length strings).
std::string fixstr(std::string_view s, std::int64_t n);

std::string mkd(double v);
double cvd(std::string_view s);  // error 5 if shorter than 8 bytes
std::string mks(double v);
double cvs(std::string_view s);
// Microsoft Binary Format (BASIC before QuickBASIC 4): MKSMBF$, CVSMBF,
// MKDMBF$, CVDMBF. Error 6 if the value does not fit, error 5 if the
// string is too short.
// VARPTR$ for DRAW and PLAY: QuickBASIC passes a variable's address; PASIC
// passes its value, marked ("\0$" + 4-byte length + bytes, "\0#" + an
// 8-byte double). expand_varptr replaces "X" + marked string with the
// string's commands and "=" + marked number with its digits (rounded for
// PLAY, `integers`), before DRAW or PLAY parse them. Error 5 for a marker
// in any other place.
std::string varptr_string(std::string_view s);
std::string varptr_number(double v);
std::string expand_varptr(std::string_view commands, bool integers);
std::string mksmbf(double v);
double cvsmbf(std::string_view s);
std::string mkdmbf(double v);
double cvdmbf(std::string_view s);
std::string mki(std::int64_t v);
std::int64_t cvi(std::string_view s);
std::string mkl(std::int64_t v);
std::int64_t cvl(std::string_view s);

// Host output stream (section 20.1).
class OutputSink {
public:
    virtual ~OutputSink() = default;
    virtual void write(std::string_view bytes) = 0;
};

// A text device PRINT writes to: the screen, the printer, or a file.
class TextOutput {
public:
    virtual ~TextOutput() = default;
    virtual void write(std::string_view bytes) = 0;
    virtual std::size_t column() const = 0;  // 0-based
    virtual std::size_t width() const { return 0; }  // 0: unlimited
};

// A TextOutput over a sink, tracking the column.
class StreamOutput final : public TextOutput {
public:
    explicit StreamOutput(OutputSink* sink = nullptr, std::size_t width = 0) : sink_(sink), width_(width) {}
    void set_sink(OutputSink* sink) { sink_ = sink; }
    // WIDTH LPRINT: from now on, lines longer than `width` are broken
    // (0: unlimited). Before, the width only moves numbers that do not fit.
    void set_width(std::size_t width) {
        width_ = width;
        wrap_ = true;
    }
    void write(std::string_view bytes) override;
    std::size_t column() const override { return column_; }
    std::size_t width() const override { return width_; }

private:
    OutputSink* sink_;
    std::size_t width_;
    bool wrap_ = false;
    std::size_t column_ = 0;
};

// PRINT semantics (print zones, TAB, SPC, numbers).
namespace print {
constexpr std::size_t kZoneWidth = 14;
void string(TextOutput& out, std::string_view s);
void integer(TextOutput& out, std::int64_t v);  // followed by a space
void number(TextOutput& out, double v, bool single = false);
void zone(TextOutput& out);
void tab(TextOutput& out, std::int64_t column);  // 1-based
void spc(TextOutput& out, std::int64_t n);
void newline(TextOutput& out);
}  // namespace print

// PRINT USING: formats items one by one against the format string.
class UsingFormatter {
public:
    void begin(std::string format);
    // Returns literal text up to the next field, then the formatted item.
    std::string number(double v);
    std::string string(std::string_view s);
    // Whether the next field takes a string (!, \  \, &); false for a
    // numeric field, and for a format without fields (number() raises 5).
    bool next_field_is_string() const;
    // Literal text up to the next field or the end of the format.
    std::string end();

private:
    std::string literal();  // literal text up to the next field, wrapping once
    std::string format_;
    std::size_t pos_ = 0;
    bool any_field_ = false;
};

// WRITE # formatting.
std::string write_string(std::string_view s);
std::string write_number(double v, bool single = false);

// DATA items and READ.
class DataReader {
public:
    // Encoded as in ir::Module::data.
    void load(std::string_view encoded);
    void restore(std::int64_t index);
    double read_number();
    std::string read_string();

private:
    struct Item {
        bool quoted;
        std::string text;
    };
    const Item& next();
    std::vector<Item> items_;
    std::size_t pos_ = 0;
};

// Splitting of INPUT lines into fields (comma separated, quoted strings).
// INPUT from the keyboard: does `line` have exactly one field per character
// of `signature` ('n' number, 's' string), with valid numbers? Otherwise
// QuickBASIC prints "Redo from start" and asks again.
bool input_line_matches(std::string_view line, std::string_view signature);

class InputFields {
public:
    explicit InputFields(std::string line) : line_(std::move(line)) {}
    // nullopt when the line has no more fields.
    std::optional<std::string> next_string();
    bool done() const { return pos_ >= line_.size(); }

private:
    std::string line_;
    std::size_t pos_ = 0;
};

// Splits a quoted or unquoted field off a stream of characters, as INPUT #
// does: leading blanks skipped, ends at ',' or newline (numbers also at a
// blank). `peek`/`get` return -1 at end of file.
template <class Peek, class Get>
std::optional<std::string> read_input_field(Peek peek, Get get, bool number) {
    int c = peek();
    while (c == ' ' || c == '\t') {
        get();
        c = peek();
    }
    if (c == -1) return std::nullopt;
    std::string out;
    if (c == '"' && !number) {
        get();
        while ((c = get()) != -1 && c != '"') out += static_cast<char>(c);
        // skip to the separator
        while ((c = peek()) != -1 && c != ',' && c != '\n' && c != '\r') get();
    } else {
        while ((c = peek()) != -1 && c != ',' && c != '\n' && c != '\r' && !(number && c == ' ')) {
            out += static_cast<char>(get());
        }
        if (!number) {
            while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
        }
    }
    // consume the separator (and blanks before it for numbers)
    while ((c = peek()) == ' ' || c == '\t') get();
    c = peek();
    if (c == ',') {
        get();
    } else if (c == '\r') {
        get();
        if (peek() == '\n') get();
    } else if (c == '\n') {
        get();
    }
    return out;
}

}  // namespace pasic::runtime
