module;
module pasic.runtime;

import std;

import :console;

namespace pasic::runtime {

namespace {

// CP437 glyphs, including the control range.
constexpr char32_t kCp437[256] = {
    0x0020, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A,
    0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193, 0x2192, 0x2190,
    0x221F, 0x2194, 0x25B2, 0x25BC, 0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027, 0x0028, 0x0029,
    0x002A, 0x002B, 0x002C, 0x002D, 0x002E, 0x002F, 0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037,
    0x0038, 0x0039, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F, 0x0040, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045,
    0x0046, 0x0047, 0x0048, 0x0049, 0x004A, 0x004B, 0x004C, 0x004D, 0x004E, 0x004F, 0x0050, 0x0051, 0x0052, 0x0053,
    0x0054, 0x0055, 0x0056, 0x0057, 0x0058, 0x0059, 0x005A, 0x005B, 0x005C, 0x005D, 0x005E, 0x005F, 0x0060, 0x0061,
    0x0062, 0x0063, 0x0064, 0x0065, 0x0066, 0x0067, 0x0068, 0x0069, 0x006A, 0x006B, 0x006C, 0x006D, 0x006E, 0x006F,
    0x0070, 0x0071, 0x0072, 0x0073, 0x0074, 0x0075, 0x0076, 0x0077, 0x0078, 0x0079, 0x007A, 0x007B, 0x007C, 0x007D,
    0x007E, 0x2302, 0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF,
    0x00EE, 0x00EC, 0x00C4, 0x00C5, 0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6,
    0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192, 0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561,
    0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C,
    0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567, 0x2568, 0x2564,
    0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6,
    0x03B5, 0x2229, 0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A,
    0x207F, 0x00B2, 0x25A0, 0x00A0,
};

std::string encode_utf8(char32_t cp) {
    std::string s;
    if (cp < 0x80) {
        s += static_cast<char>(cp);
    } else if (cp < 0x800) {
        s += static_cast<char>(0xC0 | (cp >> 6));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        s += static_cast<char>(0xE0 | (cp >> 12));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return s;
}

const std::array<std::string, 256>& utf8_table() {
    static const std::array<std::string, 256> table = [] {
        std::array<std::string, 256> t;
        for (int i = 0; i < 256; ++i) t[static_cast<std::size_t>(i)] = encode_utf8(kCp437[i]);
        t[0] = " ";
        return t;
    }();
    return table;
}

// CGA color number -> ANSI color number.
constexpr int kAnsiColor[8] = {0, 4, 2, 6, 1, 5, 3, 7};

}  // namespace

std::string_view cp437_to_utf8(unsigned char c) { return utf8_table()[c]; }

unsigned char unicode_to_cp437(char32_t cp) {
    if (cp < 0x80) return static_cast<unsigned char>(cp);
    for (int i = 128; i < 256; ++i) {
        if (kCp437[i] == cp) return static_cast<unsigned char>(i);
    }
    return '?';
}

// ---------------------------------------------------------------- Console

Console::Console(OutputSink& sink, Mode mode) : sink_(sink), mode_(mode) {
    if (mode_ == Mode::Ansi) {
        out_ += "\x1b[0m\x1b[2J";
        term_attr_ = -1;
    }
}

std::string_view Console::enter_sequence() { return "\x1b[?1049h\x1b[?25l\x1b[H"; }
std::string_view Console::leave_sequence() { return "\x1b[0m\x1b[?25h\x1b[?1049l"; }

std::uint8_t Console::attr() const {
    return static_cast<std::uint8_t>(((fg_ & 16) ? 0x80 : 0) | ((bg_ & 7) << 4) | (fg_ & 15));
}

void Console::sgr(std::uint8_t a) {
    if (term_attr_ == a) return;
    int fg = a & 15;
    int bg = (a >> 4) & 7;
    int fg_code = (fg & 8 ? 90 : 30) + kAnsiColor[fg & 7];
    out_ += std::format("\x1b[0;{}{};{}m", (a & 0x80) ? "5;" : "", fg_code, 40 + kAnsiColor[bg]);
    term_attr_ = a;
}

void Console::draw(int row, int col) {
    dirty_ = true;
    if (mode_ != Mode::Ansi) return;
    if (term_row_ != row || term_col_ != col) out_ += std::format("\x1b[{};{}H", row + 1, col + 1);
    const Cell& cell = cells_[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
    sgr(cell.attr);
    out_ += cp437_to_utf8(cell.ch);
    term_row_ = row;
    term_col_ = col + 1;
    if (term_col_ >= kCols) term_row_ = term_col_ = -1;  // terminal wrap state unknown
}

void Console::redraw(int top, int bottom) {
    for (int r = top; r <= bottom; ++r) {
        for (int c = 0; c < kCols; ++c) draw(r, c);
    }
}

void Console::write(std::string_view bytes) {
    for (char c : bytes) put(static_cast<unsigned char>(c));
    if (out_.size() > 65536) flush();
}

void Console::put(unsigned char c) {
    switch (c) {
        case '\n':
        case '\r':
            newline();
            return;
        case 7:
            beep();
            return;
        case '\t': {
            int next = (std::min(col_, kCols - 1) / 8 + 1) * 8;
            while (col_ < next && col_ < kCols) put(' ');
            return;
        }
        default:
            break;
    }
    if (col_ >= kCols) newline();
    Cell& cell = cells_[static_cast<std::size_t>(row_)][static_cast<std::size_t>(col_)];
    cell.ch = c;
    cell.attr = attr();
    draw(row_, col_);
    ++col_;
}

void Console::newline() {
    col_ = 0;
    if (row_ == view_bottom_) {
        scroll_up(view_top_, view_bottom_);
    } else if (row_ < kRows - 1) {
        ++row_;
    }
    dirty_ = true;
}

void Console::scroll_up(int top, int bottom) {
    for (int r = top; r < bottom; ++r) cells_[static_cast<std::size_t>(r)] = cells_[static_cast<std::size_t>(r + 1)];
    for (auto& cell : cells_[static_cast<std::size_t>(bottom)]) cell = Cell{' ', attr()};
    redraw(top, bottom);
}

void Console::cls(std::int64_t mode) {
    if (mode < -1 || mode > 2) raise(5);
    int top = view_top_;
    int bottom = view_bottom_;
    if (mode == 0) {
        top = 0;
        bottom = kRows - 1;
    }
    for (int r = top; r <= bottom; ++r) {
        for (auto& cell : cells_[static_cast<std::size_t>(r)]) cell = Cell{' ', attr()};
    }
    redraw(top, bottom);
    row_ = top;
    col_ = 0;
    dirty_ = true;
}

void Console::locate(std::int64_t row, std::int64_t col, std::int64_t cursor) {
    if (row != -1 && (row < 1 || row > kRows)) raise(5);
    if (col != -1 && (col < 1 || col > kCols)) raise(5);
    if (row != -1) row_ = static_cast<int>(row - 1);
    if (col != -1) col_ = static_cast<int>(col - 1);
    if (cursor != -1) cursor_visible_ = cursor != 0;
}

void Console::color(std::int64_t fg, std::int64_t bg) {
    if (fg != -1 && (fg < 0 || fg > 31)) raise(5);
    if (bg != -1 && (bg < 0 || bg > 15)) raise(5);
    if (fg != -1) fg_ = static_cast<int>(fg);
    if (bg != -1) bg_ = static_cast<int>(bg & 7);
}

void Console::view_print(std::int64_t top, std::int64_t bottom) {
    if (top == 0 && bottom == 0) {
        view_top_ = 0;
        view_bottom_ = kRows - 1;
    } else {
        if (top < 1 || bottom > kRows || top > bottom) raise(5);
        view_top_ = static_cast<int>(top - 1);
        view_bottom_ = static_cast<int>(bottom - 1);
    }
    row_ = view_top_;
    col_ = 0;
}

void Console::width(std::int64_t cols, std::int64_t rows) {
    if (cols != -1 && cols != kCols) raise(5, "only WIDTH 80 is supported");
    if (rows != -1 && rows != kRows) raise(5, "only 25 rows are supported");
}

void Console::screen(std::int64_t mode) {
    if (mode != 0) raise(5, "only SCREEN 0 (text mode) is supported");
}

std::int64_t Console::screen_at(std::int64_t row, std::int64_t col, bool attribute) const {
    if (row < 1 || row > kRows || col < 1 || col > kCols) raise(5);
    const Cell& c = cells_[static_cast<std::size_t>(row - 1)][static_cast<std::size_t>(col - 1)];
    return attribute ? c.attr : c.ch;
}

void Console::beep() {
    if (mode_ == Mode::Ansi) out_ += '\a';
}

void Console::set_cursor(int row, int col) {
    row_ = std::clamp(row, 0, kRows - 1);
    col_ = std::clamp(col, 0, kCols - 1);
}

void Console::scroll_window(int top, int left, int bottom, int right, int lines, std::uint8_t attr, bool up) {
    top = std::clamp(top, 0, kRows - 1);
    bottom = std::clamp(bottom, 0, kRows - 1);
    left = std::clamp(left, 0, kCols - 1);
    right = std::clamp(right, 0, kCols - 1);
    if (top > bottom || left > right) return;
    int height = bottom - top + 1;
    if (lines <= 0 || lines > height) lines = height;
    auto at = [&](int r, int c) -> Cell& { return cells_[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)]; };
    if (up) {
        for (int r = top; r <= bottom; ++r) {
            for (int c = left; c <= right; ++c) at(r, c) = r + lines <= bottom ? at(r + lines, c) : Cell{' ', attr};
        }
    } else {
        for (int r = bottom; r >= top; --r) {
            for (int c = left; c <= right; ++c) at(r, c) = r - lines >= top ? at(r - lines, c) : Cell{' ', attr};
        }
    }
    for (int r = top; r <= bottom; ++r) {
        for (int c = left; c <= right; ++c) draw(r, c);
    }
}

void Console::flush() {
    if (mode_ == Mode::Ansi) {
        int col = std::min(col_, kCols - 1);
        out_ += std::format("\x1b[{};{}H", row_ + 1, col + 1);
        term_row_ = row_;
        term_col_ = col;
        out_ += cursor_visible_ ? "\x1b[?25h" : "\x1b[?25l";
    }
    if (!out_.empty()) {
        sink_.write(out_);
        out_.clear();
    }
}

std::string Console::snapshot() const {
    std::vector<std::string> rows;
    for (const auto& row : cells_) {
        std::string line;
        std::size_t end = row.size();
        while (end > 0 && (row[end - 1].ch == ' ' || row[end - 1].ch == 0)) --end;
        for (std::size_t c = 0; c < end; ++c) line += cp437_to_utf8(row[c].ch);
        rows.push_back(std::move(line));
    }
    while (!rows.empty() && rows.back().empty()) rows.pop_back();
    std::string out;
    for (const auto& r : rows) out += r + "\n";
    return out;
}

// ------------------------------------------------------------- keyboard

namespace {

std::string scan(char code) { return std::string(1, '\0') + code; }

// Escape sequence (after ESC) -> INKEY$ string; empty if unknown.
std::string translate(std::string_view seq) {
    static const std::map<std::string_view, char> table = {
        {"[A", 'H'}, {"[B", 'P'}, {"[C", 'M'}, {"[D", 'K'}, {"OA", 'H'}, {"OB", 'P'}, {"OC", 'M'},
        {"OD", 'K'}, {"[H", 'G'}, {"[F", 'O'}, {"OH", 'G'}, {"OF", 'O'}, {"[1~", 'G'}, {"[7~", 'G'},
        {"[4~", 'O'}, {"[8~", 'O'}, {"[5~", 'I'}, {"[6~", 'Q'}, {"[2~", 'R'}, {"[3~", 'S'}, {"OP", ';'},
        {"OQ", '<'}, {"OR", '='}, {"OS", '>'}, {"[11~", ';'}, {"[12~", '<'}, {"[13~", '='}, {"[14~", '>'},
        {"[15~", '?'}, {"[17~", '@'}, {"[18~", 'A'}, {"[19~", 'B'}, {"[20~", 'C'}, {"[21~", 'D'},
        {"[Z", '\x0F'},
    };
    auto it = table.find(seq);
    return it == table.end() ? std::string() : scan(it->second);
}

}  // namespace

void KeyDecoder::feed(std::string_view bytes, bool complete) {
    partial_ += bytes;
    decode(complete);
}

std::string KeyDecoder::pop() {
    std::string k = std::move(keys_.front());
    keys_.pop_front();
    return k;
}

void KeyDecoder::decode(bool complete) {
    std::size_t i = 0;
    while (i < partial_.size()) {
        auto c = static_cast<unsigned char>(partial_[i]);
        if (c == 0x1b) {
            if (i + 1 >= partial_.size()) {
                if (!complete) break;
                keys_.emplace_back("\x1b");
                ++i;
                continue;
            }
            char intro = partial_[i + 1];
            if (intro != '[' && intro != 'O') {
                keys_.emplace_back("\x1b");
                ++i;
                continue;
            }
            // CSI/SS3: parameters, then a final byte in 0x40..0x7E.
            std::size_t j = i + 2;
            while (j < partial_.size() && ((partial_[j] >= '0' && partial_[j] <= '9') || partial_[j] == ';')) ++j;
            if (j >= partial_.size()) {
                if (!complete) break;
                keys_.emplace_back("\x1b");
                ++i;
                continue;
            }
            std::string key = translate(std::string_view(partial_).substr(i + 1, j - i));
            if (!key.empty()) keys_.push_back(std::move(key));
            i = j + 1;
            continue;
        }
        if (c >= 0x80) {
            // UTF-8 sequence -> CP437
            std::size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (i + len > partial_.size()) {
                if (!complete) break;
                len = partial_.size() - i;
            }
            char32_t cp = len == 1 ? c : c & (0x7F >> len);
            for (std::size_t k = 1; k < len; ++k) cp = (cp << 6) | (static_cast<unsigned char>(partial_[i + k]) & 0x3F);
            keys_.emplace_back(1, static_cast<char>(unicode_to_cp437(cp)));
            i += len;
            continue;
        }
        if (c == '\n') c = '\r';
        if (c == 0x7f) c = 8;
        keys_.emplace_back(1, static_cast<char>(c));
        ++i;
    }
    partial_.erase(0, i);
}

// ------------------------------------------------------------ DOS memory

namespace {
constexpr std::int64_t kDefaultSegment = 0x1000;  // "DGROUP"
constexpr std::int64_t kVariableSegments = 0x4000;
}  // namespace

DosMemory::DosMemory() : memory_(1 << 20, 0), segment_(kDefaultSegment) {
    memory_[0x417] = 0x20;  // keyboard flags: Num Lock on
}

void DosMemory::def_seg(std::int64_t segment) {
    if (segment == -1) segment = kDefaultSegment;
    if (segment < 0 || segment > 0xFFFF) raise(5);
    segment_ = segment;
}

std::uint32_t DosMemory::address(std::int64_t offset) const {
    if (offset < -32768 || offset > 65535) raise(5);
    return static_cast<std::uint32_t>((segment_ * 16 + (offset & 0xFFFF)) & 0xFFFFF);
}

std::int64_t DosMemory::peek(std::int64_t offset) const { return memory_[address(offset)]; }

void DosMemory::poke(std::int64_t offset, std::int64_t value) {
    if (value < 0 || value > 255) raise(5);
    memory_[address(offset)] = static_cast<std::uint8_t>(value);
}

std::int64_t DosMemory::varseg(const std::string& name) {
    auto it = segments_.find(name);
    if (it != segments_.end()) return it->second;
    // 4 KiB per variable
    std::int64_t seg = kVariableSegments + static_cast<std::int64_t>(segments_.size()) * 0x100;
    if (seg > 0xFF00) raise(7);
    segments_.emplace(name, seg);
    return seg;
}

std::int64_t DosMemory::varptr(std::int64_t key, std::int64_t element_size) {
    return key <= 0 ? 0 : (key - 1) * element_size;
}

void DosMemory::call_absolute(std::int64_t offset, Console* console) {
    std::uint16_t reg[8] = {};  // AX CX DX BX SP BP SI DI
    auto r8 = [&](int n) -> std::uint8_t {
        std::uint16_t v = reg[n & 3];
        return static_cast<std::uint8_t>(n < 4 ? v & 0xFF : v >> 8);
    };
    auto set_r8 = [&](int n, std::uint8_t v) {
        std::uint16_t& r = reg[n & 3];
        r = n < 4 ? static_cast<std::uint16_t>((r & 0xFF00) | v) : static_cast<std::uint16_t>((r & 0x00FF) | (v << 8));
    };
    std::int64_t ip = offset & 0xFFFF;
    auto fetch = [&]() { return static_cast<std::uint8_t>(peek(ip++ & 0xFFFF)); };
    for (int steps = 0; steps < 10000; ++steps) {
        std::uint8_t op = fetch();
        if (op >= 0xB0 && op <= 0xB7) {
            set_r8(op - 0xB0, fetch());
        } else if (op >= 0xB8 && op <= 0xBF) {
            std::uint16_t lo = fetch();
            std::uint16_t hi = fetch();
            reg[op - 0xB8] = static_cast<std::uint16_t>(lo | (hi << 8));
        } else if (op == 0xCD) {
            std::uint8_t vector = fetch();
            if (vector != 0x10) raise(5, std::format("unsupported interrupt {:02X}h in CALL ABSOLUTE", vector));
            std::uint8_t ah = r8(4);
            if (!console) continue;
            if (ah == 0x06 || ah == 0x07) {
                console->scroll_window(r8(5), r8(1), r8(6), r8(2), r8(0), r8(7), ah == 0x06);
            } else if (ah == 0x02) {
                console->set_cursor(r8(6), r8(2));
            } else {
                raise(5, std::format("unsupported INT 10h function {:02X}h in CALL ABSOLUTE", ah));
            }
        } else if (op == 0x55 || op == 0x5D || op == 0x90 || op == 0xFC) {
            // PUSH BP, POP BP, NOP, CLD
        } else if (op == 0x8B && peek(ip & 0xFFFF) == 0xEC) {
            ++ip;  // MOV BP, SP
        } else if (op == 0xCB || op == 0xC3) {
            return;
        } else if (op == 0xCA || op == 0xC2) {
            return;  // RET n
        } else {
            raise(5, std::format("unsupported machine code {:02X}h in CALL ABSOLUTE", op));
        }
    }
    raise(5, "CALL ABSOLUTE did not return");
}

}  // namespace pasic::runtime
