// Graphics capability (designs/GRAPHICS.md): QuickBASIC's SCREEN modes and
// drawing statements. The pixels live in surfaces the host provides (a GD
// image on Zend, memory in the IR interpreter); this module keeps the
// screen state (mode, pages, palette, viewport, window, graphics cursor)
// and implements the drawing algorithms, so all hosts draw the same pixels.
//
// Coordinates passed in are logical (WINDOW applies); colours are
// attributes (palette indexes), or GD colour values on a true-colour
// SCREEN IMAGE. -1 means "not given" wherever an argument is optional.

module;
export module pasic.runtime:graphics;

import std;

import :core;

export namespace pasic::runtime {

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};

// A drawing surface. Palette surfaces store attributes (0-255); true-colour
// surfaces store GD colours (0x7F000000 alpha, 0xRRGGBB).
class Surface {
public:
    virtual ~Surface() = default;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual bool true_colour() const = 0;
    // Callers keep x and y inside the surface.
    virtual std::uint32_t get(int x, int y) const = 0;
    virtual void set(int x, int y, std::uint32_t colour) = 0;
    virtual void fill_span(int x1, int x2, int y, std::uint32_t colour) {
        for (int x = x1; x <= x2; ++x) set(x, y, colour);
    }
    // Palette surfaces: entries in use, and their colours.
    virtual int palette_size() const = 0;
    virtual Rgb palette(int index) const = 0;
    virtual void set_palette(int index, Rgb rgb) = 0;
    // Called before each statement that draws: hosts whose pixels can move
    // between statements (GD) look them up again.
    virtual void refresh() {}
};

// A surface in memory (the IR interpreter, tests).
class MemorySurface final : public Surface {
public:
    MemorySurface(int width, int height, bool true_colour = false);
    int width() const override { return width_; }
    int height() const override { return height_; }
    bool true_colour() const override { return true_colour_; }
    std::uint32_t get(int x, int y) const override { return pixels_[static_cast<std::size_t>(y * width_ + x)]; }
    void set(int x, int y, std::uint32_t colour) override { pixels_[static_cast<std::size_t>(y * width_ + x)] = colour; }
    int palette_size() const override { return palette_size_; }
    Rgb palette(int index) const override { return palette_[static_cast<std::size_t>(index)]; }
    void set_palette(int index, Rgb rgb) override;

private:
    int width_, height_;
    bool true_colour_;
    std::vector<std::uint32_t> pixels_;
    std::array<Rgb, 256> palette_{};
    int palette_size_ = 0;
};

// The PASIC font (CP437): `height` rows of one byte each, bit 7 the
// leftmost pixel. Heights 8, 14 and 16.
std::span<const std::uint8_t> glyph(int height, unsigned char code);

// Graphics arrays (GET, PUT, PALETTE USING) hold bytes, little endian.
// Element codes: 2 or 4 integer bytes, -4 SINGLE, -8 DOUBLE.
std::size_t element_size(std::int64_t code);
void append_element(std::string& out, std::int64_t code, std::int64_t i, double d);
// Element `n` of `bytes` (missing bytes 0): integer codes fill `i`, float
// codes `d`.
struct Element {
    std::int64_t i = 0;
    double d = 0;
};
Element element_at(std::string_view bytes, std::int64_t code, std::size_t n);
// PALETTE USING: the elements as colours (-1 keeps an attribute).
std::vector<std::int64_t> element_integers(std::string_view bytes, std::int64_t code);

class Graphics;

// IPRINT's text device: PRINT formatting, drawn into the image.
class ImageText final : public TextOutput {
public:
    explicit ImageText(Graphics& g) : g_(g) {}
    void write(std::string_view bytes) override;
    std::size_t column() const override { return column_; }

private:
    friend class Graphics;
    Graphics& g_;
    int origin_x_ = 0;  // physical x of the line start
    int x_ = 0, y_ = 0;  // physical top-left of the next cell
    std::size_t column_ = 0;
};

class Graphics {
public:
    // Creates a palette surface for a mode page, all pixels 0.
    using SurfaceFactory = std::function<std::unique_ptr<Surface>(int width, int height)>;

    explicit Graphics(SurfaceFactory factory) : factory_(std::move(factory)), text_(*this) {}

    // SCREEN mode, colorswitch, apage, vpage (-1: not given). Mode 0 ends
    // graphics; mode -1 keeps the mode and switches pages.
    void screen(std::int64_t mode, std::int64_t colorswitch, std::int64_t apage, std::int64_t vpage);
    // SCREEN IMAGE: draw into an existing image (one page, any size).
    void attach(std::unique_ptr<Surface> surface);
    bool active() const { return mode_ != 0; }
    int mode() const { return mode_; }  // -1: SCREEN IMAGE
    int page_count() const { return static_cast<int>(pages_.size()); }
    int active_page() const { return apage_; }
    Surface& page(int n);  // error 5 outside graphics or out of range

    void color(std::int64_t fg, std::int64_t bg);
    void cls();  // clears the viewport to the background

    void pset(double x, double y, bool step, std::int64_t colour, bool preset);
    // box: 0 line, 1 B, 2 BF. style: -1 solid.
    void line(bool has_start, double x1, double y1, bool step1, double x2, double y2, bool step2,
              std::int64_t colour, int box, std::int64_t style);
    // Angles and aspect are NaN when not given.
    void circle(double x, double y, bool step, double r, std::int64_t colour, double start, double end, double aspect);
    // tile: empty for a solid colour.
    void paint(double x, double y, bool step, std::int64_t colour, std::string_view tile, std::int64_t border);
    void draw(std::string_view commands);

    std::int64_t point(double x, double y);
    double point_info(std::int64_t n);
    double pmap(double value, std::int64_t n);

    void view(bool screen, double x1, double y1, double x2, double y2, std::int64_t fill, std::int64_t border);
    void view_reset();
    void window(bool screen, double x1, double y1, double x2, double y2);
    void window_reset();

    void palette(std::int64_t attribute, std::int64_t colour);
    void palette_reset();
    void palette_using(std::span<const std::int64_t> colours);

    // GET: the rectangle in QuickBASIC's array layout.
    std::string get_image(double x1, double y1, bool step1, double x2, double y2, bool step2);
    // PUT: verb 0 PSET, 1 PRESET, 2 AND, 3 OR, 4 XOR.
    void put_image(double x, double y, bool step, std::string_view image, int verb);
    void pcopy(std::int64_t source, std::int64_t destination);

    // IPRINT
    void text_position(bool has_position, double x, double y, bool step);
    ImageText& text() { return text_; }

private:
    friend class ImageText;
    struct Viewport {
        int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        bool relative = false;  // VIEW without SCREEN: coordinates relative to its corner
    };
    struct Window {
        bool active = false;
        bool screen = false;  // WINDOW SCREEN: y grows downward
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    };

    void require_active() const;
    void reset_state();
    Surface& surface();  // the active page, refreshed
    int colours() const;  // attributes of the mode; 0 for true colour
    bool direct() const { return direct_; }
    std::uint32_t pixel_value(std::int64_t colour) const;
    std::int64_t check_colour(std::int64_t colour) const;
    std::int64_t read(Surface& s, int x, int y) const;
    bool inside(int x, int y) const;
    void plot(Surface& s, int x, int y, std::uint32_t value);
    void raw_line(Surface& s, int x1, int y1, int x2, int y2, std::uint32_t value, std::uint32_t style, int& bit);
    void fill_rect(Surface& s, int x1, int y1, int x2, int y2, std::uint32_t value);
    void paint_at(int px, int py, std::int64_t colour, std::string_view tile, std::int64_t border);
    void apply_palette(int attribute, Rgb rgb);
    Rgb mode_colour(std::int64_t colour) const;  // PALETTE's colour argument

    // Logical <-> physical (absolute pixel) coordinates.
    double to_px(double x) const;
    double to_py(double y) const;
    double from_px(double px) const;
    double from_py(double py) const;
    std::pair<int, int> physical(double x, double y) const;
    std::pair<double, double> resolve(double x, double y, bool step) const;  // STEP applied

    SurfaceFactory factory_;
    std::vector<std::unique_ptr<Surface>> pages_;
    int mode_ = 0;
    bool direct_ = false;  // true-colour SCREEN IMAGE
    int apage_ = 0, vpage_ = 0;
    std::vector<Rgb> palette_;  // the attributes' colours (mode screens)
    std::int64_t fg_ = 0, bg_ = 0;
    Viewport view_;
    Window window_;
    double last_x_ = 0, last_y_ = 0;  // graphics cursor, logical
    double draw_angle_ = 0;  // DRAW A/TA, degrees
    int draw_scale_ = 4;     // DRAW S: quarter pixels per unit
    ImageText text_;
};

}  // namespace pasic::runtime
