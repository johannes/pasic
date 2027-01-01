// Console capability (DESIGN.md section 14.9): an 80x25 text screen with
// colors, a cursor, and a text viewport (VIEW PRINT), the keyboard
// (INKEY$), and the emulated DOS memory that old programs poke at.
//
// The screen is a shadow buffer of CP437 cells. In ANSI mode every change
// is also rendered to the terminal as UTF-8 with escape sequences; in
// snapshot mode (tests, pipes) nothing is rendered and the host prints the
// screen text at key presses and at the end.

module;
export module pasic.runtime:console;

import std;

import :core;

export namespace pasic::runtime {

// UTF-8 for a CP437 byte (control range uses the CP437 glyphs too).
std::string_view cp437_to_utf8(unsigned char c);
// CP437 byte for a Unicode code point, or '?'.
unsigned char unicode_to_cp437(char32_t cp);

class Console final : public TextOutput {
public:
    enum class Mode { Ansi, Snapshot };
    static constexpr int kRows = 25;
    static constexpr int kCols = 80;

    Console(OutputSink& sink, Mode mode);

    Mode mode() const { return mode_; }

    // TextOutput (PRINT to the screen)
    void write(std::string_view bytes) override;
    std::size_t column() const override { return static_cast<std::size_t>(col_ >= kCols ? kCols - 1 : col_); }
    std::size_t width() const override { return kCols; }

    void cls(std::int64_t mode);  // -1: no argument
    void locate(std::int64_t row, std::int64_t col, std::int64_t cursor);  // -1: unchanged
    void color(std::int64_t fg, std::int64_t bg);
    void view_print(std::int64_t top, std::int64_t bottom);  // 0, 0: whole screen
    void width(std::int64_t cols, std::int64_t rows);
    void screen(std::int64_t mode);
    void beep();
    std::int64_t csrlin() const { return row_ + 1; }
    std::int64_t pos() const { return (col_ >= kCols ? kCols - 1 : col_) + 1; }
    // SCREEN(row, col[, attribute]): the character code at a position, or
    // with attribute <> 0 its colour attribute. Error 5 outside the screen.
    std::int64_t screen_at(std::int64_t row, std::int64_t col, bool attribute) const;
    // BIOS INT 10h AH=06/07 (0-based, inclusive).
    void scroll_window(int top, int left, int bottom, int right, int lines, std::uint8_t attr, bool up);
    void set_cursor(int row, int col);  // 0-based (BIOS)

    // ANSI mode: sends pending output and places the terminal cursor.
    void flush();
    // Screen text as UTF-8, trailing blanks and blank rows removed.
    std::string snapshot() const;
    bool dirty() const { return dirty_; }
    void clear_dirty() { dirty_ = false; }

    // Terminal setup/teardown sequences for ANSI mode.
    static std::string_view enter_sequence();
    static std::string_view leave_sequence();

private:
    struct Cell {
        unsigned char ch = ' ';
        std::uint8_t attr = 0x07;
    };
    void put(unsigned char c);
    void newline();
    void scroll_up(int top, int bottom);
    void draw(int row, int col);
    void redraw(int top, int bottom);
    void sgr(std::uint8_t attr);
    std::uint8_t attr() const;

    OutputSink& sink_;
    Mode mode_;
    std::array<std::array<Cell, kCols>, kRows> cells_{};
    int row_ = 0;
    int col_ = 0;  // kCols: pending wrap
    int fg_ = 7;
    int bg_ = 0;
    int view_top_ = 0;
    int view_bottom_ = kRows - 1;
    bool cursor_visible_ = false;
    bool dirty_ = false;

    // ANSI renderer state
    std::string out_;
    int term_row_ = -1;
    int term_col_ = -1;
    int term_attr_ = -1;
};

// Decodes terminal input bytes into QuickBASIC INKEY$ strings: one
// character, or CHR$(0) + scan code for cursor and function keys.
class KeyDecoder {
public:
    // Adds input bytes; `complete` says no more bytes follow right now, so a
    // lone ESC is the Escape key.
    void feed(std::string_view bytes, bool complete);
    bool empty() const { return keys_.empty(); }
    std::string pop();
    bool pending() const { return !partial_.empty(); }

private:
    void decode(bool complete);
    std::string partial_;
    std::deque<std::string> keys_;
};

// Emulated real-mode memory for PEEK, POKE, DEF SEG, VARPTR, VARSEG, and
// CALL ABSOLUTE (a tiny x86 subset: MOV immediate, INT 10h scrolling, RET).
class DosMemory {
public:
    DosMemory();
    void def_seg(std::int64_t segment);  // -1: the default data segment
    std::int64_t peek(std::int64_t offset) const;
    void poke(std::int64_t offset, std::int64_t value);
    std::int64_t varseg(const std::string& name);
    static std::int64_t varptr(std::int64_t key, std::int64_t element_size);
    void call_absolute(std::int64_t offset, Console* console);

private:
    std::uint32_t address(std::int64_t offset) const;
    std::vector<std::uint8_t> memory_;
    std::int64_t segment_;
    std::map<std::string, std::int64_t> segments_;
};

}  // namespace pasic::runtime
