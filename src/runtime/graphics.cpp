// Graphics capability: screen state and drawing algorithms (designs/GRAPHICS.md).

module;

module pasic.runtime;

import std;

import :core;
import :graphics;

namespace pasic::runtime {

namespace {

struct ModeInfo {
    int mode, width, height, colours;
    int bits;    // bits per pixel per plane (GET/PUT, PAINT tiles)
    int planes;  // 4 for the 16-colour EGA/VGA modes
    int font;    // IPRINT cell height
    int pages;
    std::int64_t foreground;
};

constexpr ModeInfo kModes[] = {
    {1, 320, 200, 4, 2, 1, 8, 1, 3},     {2, 640, 200, 2, 1, 1, 8, 1, 1},
    {7, 320, 200, 16, 1, 4, 8, 8, 15},   {8, 640, 200, 16, 1, 4, 8, 4, 15},
    {9, 640, 350, 16, 1, 4, 14, 2, 15},  {11, 640, 480, 2, 1, 1, 16, 1, 1},
    {12, 640, 480, 16, 1, 4, 16, 1, 15}, {13, 320, 200, 256, 8, 1, 8, 1, 15},
};

const ModeInfo* mode_info(int mode) {
    for (const auto& m : kModes) {
        if (m.mode == mode) return &m;
    }
    return nullptr;
}

// 6-bit VGA DAC value to 8 bits.
std::uint8_t dac(int v) { return static_cast<std::uint8_t>((v * 255 + 31) / 63); }

// The 16 CGA/EGA colours.
constexpr Rgb kEga16[16] = {
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0xAA}, {0x00, 0xAA, 0x00}, {0x00, 0xAA, 0xAA},
    {0xAA, 0x00, 0x00}, {0xAA, 0x00, 0xAA}, {0xAA, 0x55, 0x00}, {0xAA, 0xAA, 0xAA},
    {0x55, 0x55, 0x55}, {0x55, 0x55, 0xFF}, {0x55, 0xFF, 0x55}, {0x55, 0xFF, 0xFF},
    {0xFF, 0x55, 0x55}, {0xFF, 0x55, 0xFF}, {0xFF, 0xFF, 0x55}, {0xFF, 0xFF, 0xFF},
};

// An EGA colour 0-63 (mode 9): bits 0-2 blue, green, red at 2/3; bits 3-5 at 1/3.
Rgb ega64(std::int64_t c) {
    auto component = [&](int high, int low) {
        return static_cast<std::uint8_t>(((c >> high) & 1) * 0xAA + ((c >> low) & 1) * 0x55);
    };
    return {component(2, 5), component(1, 4), component(0, 3)};
}

// The VGA BIOS's default 256-colour palette (mode 13).
std::vector<Rgb> vga256() {
    std::vector<Rgb> p(kEga16, kEga16 + 16);
    constexpr int greys[16] = {0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63};
    for (int g : greys) p.push_back({dac(g), dac(g), dac(g)});
    // Hue wheels: 24 hues at three saturations, in three intensities.
    constexpr int levels[9][5] = {
        {0, 16, 31, 47, 63}, {31, 39, 47, 55, 63}, {45, 49, 54, 58, 63},
        {0, 7, 14, 21, 28},  {14, 17, 21, 24, 28}, {20, 22, 24, 26, 28},
        {0, 4, 8, 12, 16},   {8, 10, 12, 14, 16},  {11, 12, 13, 15, 16},
    };
    constexpr int wheel[24][3] = {
        {0, 0, 4}, {1, 0, 4}, {2, 0, 4}, {3, 0, 4}, {4, 0, 4}, {4, 0, 3}, {4, 0, 2}, {4, 0, 1},
        {4, 0, 0}, {4, 1, 0}, {4, 2, 0}, {4, 3, 0}, {4, 4, 0}, {3, 4, 0}, {2, 4, 0}, {1, 4, 0},
        {0, 4, 0}, {0, 4, 1}, {0, 4, 2}, {0, 4, 3}, {0, 4, 4}, {0, 3, 4}, {0, 2, 4}, {0, 1, 4},
    };
    for (const auto& l : levels) {
        for (const auto& w : wheel) p.push_back({dac(l[w[0]]), dac(l[w[1]]), dac(l[w[2]])});
    }
    while (p.size() < 256) p.push_back({0, 0, 0});
    return p;
}

std::vector<Rgb> default_palette(int mode) {
    switch (mode) {
        case 1: return {kEga16[0], kEga16[11], kEga16[13], kEga16[15]};
        case 2:
        case 11: return {kEga16[0], kEga16[15]};
        case 13: return vga256();
        default: return {kEga16, kEga16 + 16};
    }
}

constexpr double kPi = 3.14159265358979323846;

int round_int(double v) {
    if (!(v > -1e9 && v < 1e9)) raise(6);
    return static_cast<int>(std::lround(v));
}

std::uint32_t gd_colour(Rgb c) { return (std::uint32_t{c.r} << 16) | (std::uint32_t{c.g} << 8) | c.b; }

}  // namespace

// ------------------------------------------------------------- surfaces

MemorySurface::MemorySurface(int width, int height, bool true_colour)
    : width_(width), height_(height), true_colour_(true_colour),
      pixels_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0) {}

void MemorySurface::set_palette(int index, Rgb rgb) {
    palette_[static_cast<std::size_t>(index)] = rgb;
    palette_size_ = std::max(palette_size_, index + 1);
}

// ------------------------------------------------------------ SCREEN

void Graphics::screen(std::int64_t mode, std::int64_t colorswitch, std::int64_t apage, std::int64_t vpage) {
    (void)colorswitch;  // colour burst on composite monitors
    if (mode == 0) {
        pages_.clear();
        mode_ = 0;
        direct_ = false;
        return;
    }
    if (mode != -1) {
        const ModeInfo* info = mode_info(static_cast<int>(mode));
        if (!info) raise(5, std::format("SCREEN {} is not available", mode));
        std::int64_t a = apage < 0 ? 0 : apage;
        std::int64_t v = vpage < 0 ? a : vpage;
        if (a >= info->pages || v >= info->pages) raise(5);
        pages_.clear();
        for (int i = 0; i < info->pages; ++i) pages_.push_back(factory_(info->width, info->height));
        mode_ = info->mode;
        direct_ = false;
        palette_ = default_palette(mode_);
        for (auto& p : pages_) {
            for (std::size_t i = 0; i < palette_.size(); ++i) p->set_palette(static_cast<int>(i), palette_[i]);
        }
        fg_ = info->foreground;
        bg_ = 0;
        apage_ = static_cast<int>(a);
        vpage_ = static_cast<int>(v);
        reset_state();
        return;
    }
    // SCREEN , , apage, vpage
    require_active();
    if (apage >= page_count() || vpage >= page_count()) raise(5);
    if (apage >= 0) apage_ = static_cast<int>(apage);
    if (vpage >= 0) vpage_ = static_cast<int>(vpage);
}

void Graphics::attach(std::unique_ptr<Surface> surface) {
    pages_.clear();
    surface->refresh();
    direct_ = surface->true_colour();
    mode_ = -1;
    palette_.clear();
    if (!direct_) {
        for (int i = 0; i < surface->palette_size(); ++i) palette_.push_back(surface->palette(i));
    }
    pages_.push_back(std::move(surface));
    apage_ = vpage_ = 0;
    if (direct_) {
        fg_ = 0xFFFFFF;
        bg_ = 0;
    } else {
        // The entries closest to white and black.
        auto closest = [&](int target) {
            std::int64_t best = 0;
            int best_d = 1 << 30;
            for (std::size_t i = 0; i < palette_.size(); ++i) {
                const Rgb& c = palette_[i];
                int d = std::abs(c.r - target) + std::abs(c.g - target) + std::abs(c.b - target);
                if (d < best_d) {
                    best_d = d;
                    best = static_cast<std::int64_t>(i);
                }
            }
            return best;
        };
        fg_ = closest(255);
        bg_ = closest(0);
    }
    reset_state();
}

void Graphics::reset_state() {
    Surface& s = *pages_[0];
    view_ = {0, 0, s.width() - 1, s.height() - 1, false};
    window_ = {};
    last_x_ = s.width() / 2;
    last_y_ = s.height() / 2;
    text_.origin_x_ = text_.x_ = text_.y_ = 0;
    text_.column_ = 0;
    draw_angle_ = 0;
    draw_scale_ = 4;
}

void Graphics::require_active() const {
    if (mode_ == 0) raise(5, "not in a graphics mode (SCREEN)");
}

Surface& Graphics::page(int n) {
    require_active();
    if (n < 0 || n >= page_count()) raise(5);
    return *pages_[static_cast<std::size_t>(n)];
}

Surface& Graphics::surface() {
    require_active();
    Surface& s = *pages_[static_cast<std::size_t>(apage_)];
    s.refresh();
    return s;
}

int Graphics::colours() const {
    if (direct_) return 0;
    if (mode_ == -1) return 256;
    return mode_info(mode_)->colours;
}

std::int64_t Graphics::check_colour(std::int64_t colour) const {
    if (direct_) {
        if (colour < 0 || colour > 0x7FFFFFFF) raise(5, std::format("colour {} out of range", colour));
        return colour;
    }
    if (colour < 0 || colour >= colours()) raise(5, std::format("colour {} out of range", colour));
    return colour;
}

// The value stored in the active page for a colour.
std::uint32_t Graphics::pixel_value(std::int64_t colour) const {
    colour = check_colour(colour);
    if (direct_) return static_cast<std::uint32_t>(colour);
    const Surface& s = *pages_[static_cast<std::size_t>(apage_)];
    if (s.true_colour()) {
        // PHP turned the image into a true-colour one: the attribute's colour.
        auto i = static_cast<std::size_t>(colour);
        return gd_colour(i < palette_.size() ? palette_[i] : s.palette(static_cast<int>(colour)));
    }
    return static_cast<std::uint32_t>(colour);
}

// The colour at a pixel, as BASIC sees it.
std::int64_t Graphics::read(Surface& s, int x, int y) const {
    std::uint32_t v = s.get(x, y);
    if (direct_ || !s.true_colour()) return v;
    // A true-colour pixel in a palette mode: the closest attribute.
    Rgb c{static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)};
    std::int64_t best = 0;
    int best_d = 1 << 30;
    for (std::size_t i = 0; i < palette_.size(); ++i) {
        int d = std::abs(palette_[i].r - c.r) + std::abs(palette_[i].g - c.g) + std::abs(palette_[i].b - c.b);
        if (d < best_d) {
            best_d = d;
            best = static_cast<std::int64_t>(i);
        }
    }
    return best;
}

// ------------------------------------------------------- coordinates

double Graphics::to_px(double x) const {
    if (window_.active) {
        return view_.x1 + (x - window_.x1) * (view_.x2 - view_.x1) / (window_.x2 - window_.x1);
    }
    return view_.relative ? x + view_.x1 : x;
}

double Graphics::to_py(double y) const {
    if (window_.active) {
        double span = view_.y2 - view_.y1;
        if (window_.screen) return view_.y1 + (y - window_.y1) * span / (window_.y2 - window_.y1);
        return view_.y1 + (window_.y2 - y) * span / (window_.y2 - window_.y1);
    }
    return view_.relative ? y + view_.y1 : y;
}

double Graphics::from_px(double px) const {
    if (window_.active) {
        return window_.x1 + (px - view_.x1) * (window_.x2 - window_.x1) / (view_.x2 - view_.x1);
    }
    return view_.relative ? px - view_.x1 : px;
}

double Graphics::from_py(double py) const {
    if (window_.active) {
        double span = window_.y2 - window_.y1;
        if (window_.screen) return window_.y1 + (py - view_.y1) * span / (view_.y2 - view_.y1);
        return window_.y2 - (py - view_.y1) * span / (view_.y2 - view_.y1);
    }
    return view_.relative ? py - view_.y1 : py;
}

std::pair<int, int> Graphics::physical(double x, double y) const { return {round_int(to_px(x)), round_int(to_py(y))}; }

std::pair<double, double> Graphics::resolve(double x, double y, bool step) const {
    if (step) return {last_x_ + x, last_y_ + y};
    return {x, y};
}

bool Graphics::inside(int x, int y) const { return x >= view_.x1 && x <= view_.x2 && y >= view_.y1 && y <= view_.y2; }

void Graphics::plot(Surface& s, int x, int y, std::uint32_t value) {
    if (inside(x, y)) s.set(x, y, value);
}

// ------------------------------------------------------------ COLOR, CLS

void Graphics::color(std::int64_t fg, std::int64_t bg) {
    require_active();
    if (mode_ == -1) {
        if (fg >= 0) fg_ = check_colour(fg);
        if (bg >= 0) bg_ = check_colour(bg);
        return;
    }
    switch (mode_) {
        case 1:
            // COLOR background, palette
            if (fg >= 0) {
                if (fg > 15) raise(5);
                apply_palette(0, kEga16[fg]);
            }
            if (bg >= 0) {
                static constexpr int even[3] = {10, 12, 14};  // green, red, yellow
                static constexpr int odd[3] = {11, 13, 15};   // cyan, magenta, white
                for (int i = 0; i < 3; ++i) apply_palette(i + 1, kEga16[bg % 2 == 0 ? even[i] : odd[i]]);
            }
            return;
        case 2: raise(5, "COLOR is not available in SCREEN 2");
        case 7:
        case 8:
        case 9:
            if (fg >= 0) fg_ = check_colour(fg);
            if (bg >= 0) {
                if (bg > (mode_ == 9 ? 63 : 15)) raise(5);
                apply_palette(0, mode_ == 9 ? ega64(bg) : kEga16[bg]);
            }
            return;
        default:  // 11, 12, 13
            if (bg >= 0) raise(5, std::format("COLOR has no background in SCREEN {}", mode_));
            if (fg >= 0) fg_ = check_colour(fg);
            return;
    }
}

void Graphics::cls() {
    Surface& s = surface();
    fill_rect(s, view_.x1, view_.y1, view_.x2, view_.y2, pixel_value(bg_));
    last_x_ = from_px((view_.x1 + view_.x2) / 2.0);
    last_y_ = from_py((view_.y1 + view_.y2) / 2.0);
    text_.origin_x_ = text_.x_ = view_.x1;
    text_.y_ = view_.y1;
    text_.column_ = 0;
}

void Graphics::fill_rect(Surface& s, int x1, int y1, int x2, int y2, std::uint32_t value) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    x1 = std::max(x1, view_.x1);
    y1 = std::max(y1, view_.y1);
    x2 = std::min(x2, view_.x2);
    y2 = std::min(y2, view_.y2);
    for (int y = y1; y <= y2; ++y) {
        if (x1 <= x2) s.fill_span(x1, x2, y, value);
    }
}

// ------------------------------------------------------------- drawing

void Graphics::pset(double x, double y, bool step, std::int64_t colour, bool preset) {
    Surface& s = surface();
    auto [lx, ly] = resolve(x, y, step);
    auto [px, py] = physical(lx, ly);
    plot(s, px, py, pixel_value(colour >= 0 ? colour : preset ? bg_ : fg_));
    last_x_ = lx;
    last_y_ = ly;
}

void Graphics::raw_line(Surface& s, int x1, int y1, int x2, int y2, std::uint32_t value, std::uint32_t style, int& bit) {
    int dx = std::abs(x2 - x1), dy = -std::abs(y2 - y1);
    int sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (style & (0x8000u >> (bit & 15))) plot(s, x1, y1, value);
        ++bit;
        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x1 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void Graphics::line(bool has_start, double x1, double y1, bool step1, double x2, double y2, bool step2,
                    std::int64_t colour, int box, std::int64_t style) {
    Surface& s = surface();
    auto [ax, ay] = has_start ? resolve(x1, y1, step1) : std::pair{last_x_, last_y_};
    // STEP on the second point is relative to the first.
    double bx = step2 ? ax + x2 : x2;
    double by = step2 ? ay + y2 : y2;
    auto [p1x, p1y] = physical(ax, ay);
    auto [p2x, p2y] = physical(bx, by);
    std::uint32_t value = pixel_value(colour >= 0 ? colour : fg_);
    std::uint32_t mask = style < 0 ? 0xFFFFu : static_cast<std::uint32_t>(style & 0xFFFF);
    int bit = 0;
    if (box == 2) {
        fill_rect(s, p1x, p1y, p2x, p2y, value);
    } else if (box == 1) {
        raw_line(s, p1x, p1y, p2x, p1y, value, mask, bit);
        raw_line(s, p2x, p1y, p2x, p2y, value, mask, bit);
        raw_line(s, p2x, p2y, p1x, p2y, value, mask, bit);
        raw_line(s, p1x, p2y, p1x, p1y, value, mask, bit);
    } else {
        raw_line(s, p1x, p1y, p2x, p2y, value, mask, bit);
    }
    last_x_ = bx;
    last_y_ = by;
}

void Graphics::circle(double x, double y, bool step, double r, std::int64_t colour, double start, double end, double aspect) {
    Surface& s = surface();
    auto [lx, ly] = resolve(x, y, step);
    auto [cx, cy] = physical(lx, ly);
    std::uint32_t value = pixel_value(colour >= 0 ? colour : fg_);
    if (std::isnan(aspect)) {
        // Round on a 4:3 screen: the pixels' aspect ratio.
        aspect = mode_ == -1 ? 1.0 : 4.0 / 3.0 * s.height() / s.width();
    }
    if (aspect <= 0) raise(5);
    double scale = window_.active ? std::abs((view_.x2 - view_.x1) / (window_.x2 - window_.x1)) : 1.0;
    double base = std::abs(r) * scale;
    double rx = aspect < 1 ? base : base / aspect;
    double ry = aspect < 1 ? base * aspect : base;
    int irx = round_int(rx), iry = round_int(ry);

    bool arc = !std::isnan(start) || !std::isnan(end);
    double a1 = std::isnan(start) ? 0.0 : start;
    double a2 = std::isnan(end) ? 2 * kPi : end;
    if (std::abs(a1) > 2 * kPi || std::abs(a2) > 2 * kPi) raise(5);
    bool radius1 = a1 < 0 || (a1 == 0 && std::signbit(a1));
    bool radius2 = a2 < 0 || (a2 == 0 && std::signbit(a2));
    a1 = std::abs(a1);
    a2 = std::abs(a2);

    auto in_arc = [&](int dx, int dy) {
        if (!arc) return true;
        double angle = std::atan2(-static_cast<double>(dy) * (irx ? irx : 1), static_cast<double>(dx) * (iry ? iry : 1));
        if (angle < 0) angle += 2 * kPi;
        constexpr double eps = 1e-9;
        if (a1 <= a2) return angle >= a1 - eps && angle <= a2 + eps;
        return angle >= a1 - eps || angle <= a2 + eps;
    };
    auto plot4 = [&](int dx, int dy) {
        for (auto [sx, sy] : {std::pair{dx, dy}, {-dx, dy}, {dx, -dy}, {-dx, -dy}}) {
            if (in_arc(sx, sy)) plot(s, cx + sx, cy + sy, value);
        }
    };
    // Midpoint ellipse.
    if (irx == 0 || iry == 0) {
        int bit = 0;
        raw_line(s, cx - irx, cy - iry, cx + irx, cy + iry, value, 0xFFFF, bit);
    } else {
        std::int64_t a2s = std::int64_t{irx} * irx, b2s = std::int64_t{iry} * iry;
        std::int64_t px = 0, py = iry;
        std::int64_t d1 = b2s - a2s * iry + a2s / 4;
        while (b2s * px <= a2s * py) {
            plot4(static_cast<int>(px), static_cast<int>(py));
            if (d1 < 0) {
                d1 += b2s * (2 * px + 3);
            } else {
                d1 += b2s * (2 * px + 3) + a2s * (-2 * py + 2);
                --py;
            }
            ++px;
        }
        std::int64_t d2 = b2s * (2 * px + 1) * (2 * px + 1) / 4 + a2s * (py - 1) * (py - 1) - a2s * b2s;
        while (py >= 0) {
            plot4(static_cast<int>(px), static_cast<int>(py));
            if (d2 > 0) {
                d2 += a2s * (-2 * py + 3);
            } else {
                d2 += b2s * (2 * px + 2) + a2s * (-2 * py + 3);
                ++px;
            }
            --py;
        }
    }
    auto radius = [&](double angle) {
        int ex = cx + round_int(std::cos(angle) * rx);
        int ey = cy - round_int(std::sin(angle) * ry);
        int bit = 0;
        raw_line(s, cx, cy, ex, ey, value, 0xFFFF, bit);
    };
    if (arc && radius1) radius(a1);
    if (arc && radius2) radius(a2);
    last_x_ = lx;
    last_y_ = ly;
}

void Graphics::paint(double x, double y, bool step, std::int64_t colour, std::string_view tile, std::int64_t border) {
    surface();
    auto [lx, ly] = resolve(x, y, step);
    auto [px, py] = physical(lx, ly);
    paint_at(px, py, colour, tile, border);
    last_x_ = lx;
    last_y_ = ly;
}

void Graphics::paint_at(int px, int py, std::int64_t colour, std::string_view tile, std::int64_t border) {
    Surface& s = surface();
    std::int64_t paint_colour = colour >= 0 ? check_colour(colour) : fg_;
    std::int64_t border_colour = border >= 0 ? check_colour(border) : (tile.empty() ? paint_colour : fg_);
    if (!inside(px, py)) return;

    // Tile patterns: rows of 8 bits per plane.
    int bits = 8, planes = 1;
    if (const ModeInfo* info = mode_info(mode_)) {
        bits = info->bits;
        planes = info->planes;
    }
    int rows = 0, tile_width = 8;
    if (!tile.empty()) {
        if (direct_) raise(5, "PAINT with a tile needs a palette image");
        if (tile.size() > 64) raise(5);
        rows = static_cast<int>((tile.size() + static_cast<std::size_t>(planes) - 1) / static_cast<std::size_t>(planes));
        tile_width = 8 / bits;
    }
    auto tile_colour = [&](int x, int y) -> std::uint32_t {
        int row = y % rows;
        int col = x % tile_width;
        std::uint32_t c = 0;
        for (int plane = 0; plane < planes; ++plane) {
            std::size_t at = static_cast<std::size_t>(row * planes + plane);
            unsigned byte = at < tile.size() ? static_cast<unsigned char>(tile[at]) : 0;
            unsigned value = (byte >> (8 - bits * (col + 1))) & ((1u << bits) - 1);
            c |= value << plane;
        }
        return pixel_value(static_cast<std::int64_t>(c) % std::max(colours(), 1));
    };

    if (read(s, px, py) == border_colour) return;
    std::uint32_t solid = pixel_value(paint_colour);
    int w = view_.x2 - view_.x1 + 1, h = view_.y2 - view_.y1 + 1;
    std::vector<bool> done(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), false);
    auto seen = [&](int x, int y) { return done[static_cast<std::size_t>((y - view_.y1) * w + (x - view_.x1))]; };
    auto fillable = [&](int x, int y) { return !seen(x, y) && read(s, x, y) != border_colour; };
    std::vector<std::pair<int, int>> stack{{px, py}};
    while (!stack.empty()) {
        auto [x, y] = stack.back();
        stack.pop_back();
        if (!fillable(x, y)) continue;
        int left = x, right = x;
        while (left > view_.x1 && fillable(left - 1, y)) --left;
        while (right < view_.x2 && fillable(right + 1, y)) ++right;
        for (int i = left; i <= right; ++i) {
            done[static_cast<std::size_t>((y - view_.y1) * w + (i - view_.x1))] = true;
            s.set(i, y, rows ? tile_colour(i, y) : solid);
        }
        for (int ny : {y - 1, y + 1}) {
            if (ny < view_.y1 || ny > view_.y2) continue;
            bool in_run = false;
            for (int i = left; i <= right; ++i) {
                bool f = fillable(i, ny);
                if (f && !in_run) stack.push_back({i, ny});
                in_run = f;
            }
        }
    }
}

// DRAW: the graphics macro language.
struct DrawState {
    Graphics& g;
    std::string_view cmds;
    std::size_t pos = 0;

    void skip() {
        while (pos < cmds.size() && (cmds[pos] == ' ' || cmds[pos] == ';' || cmds[pos] == '\t')) ++pos;
    }
    bool at_number() {
        skip();
        if (pos >= cmds.size()) return false;
        char c = cmds[pos];
        if (c == '=') raise(5, "DRAW: = needs VARPTR$ of a number");
        return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.';
    }
    double number() {
        skip();
        std::size_t start = pos;
        if (pos < cmds.size() && (cmds[pos] == '-' || cmds[pos] == '+')) ++pos;
        while (pos < cmds.size() && ((cmds[pos] >= '0' && cmds[pos] <= '9') || cmds[pos] == '.')) ++pos;
        std::string_view text = cmds.substr(start, pos - start);
        if (text.empty() || text == "-" || text == "+") raise(5, "DRAW: number expected");
        return parse_number(text).value_or(0.0);
    }
};

void Graphics::draw(std::string_view raw) {
    std::string expanded = expand_varptr(raw, false);
    std::string_view commands = expanded;
    Surface& s = surface();
    DrawState st{*this, commands};
    double x = to_px(last_x_), y = to_py(last_y_);
    double degrees = draw_angle_;
    int units = draw_scale_;
    std::int64_t colour = fg_;
    bool blind = false, back = false;
    for (;;) {
        st.skip();
        if (st.pos >= commands.size()) break;
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(commands[st.pos++])));
        double dx = 0, dy = 0;
        bool move = true;
        switch (c) {
            case 'U': dy = -1; break;
            case 'D': dy = 1; break;
            case 'L': dx = -1; break;
            case 'R': dx = 1; break;
            case 'E': dx = 1, dy = -1; break;
            case 'F': dx = 1, dy = 1; break;
            case 'G': dx = -1, dy = 1; break;
            case 'H': dx = -1, dy = -1; break;
            case 'M': move = false; break;
            default: move = false; break;
        }
        if (c == 'B') {
            blind = true;
            continue;
        }
        if (c == 'N') {
            back = true;
            continue;
        }
        if (c == 'X') raise(5, "DRAW: X needs VARPTR$ of a string");
        double nx = x, ny = y;
        if (move) {
            double n = st.at_number() ? st.number() : 1.0;
            double len = n * units / 4.0;
            double rad = degrees * kPi / 180.0;
            double rx = dx * std::cos(rad) + dy * std::sin(rad);
            double ry = -dx * std::sin(rad) + dy * std::cos(rad);
            nx = x + rx * len;
            ny = y + ry * len;
        } else if (c == 'M') {
            st.skip();
            bool relative = st.pos < commands.size() && (commands[st.pos] == '+' || commands[st.pos] == '-');
            double mx = st.number();
            st.skip();
            if (st.pos >= commands.size() || commands[st.pos] != ',') raise(5, "DRAW M: ',' expected");
            ++st.pos;
            double my = st.number();
            if (relative) {
                nx = x + mx * units / 4.0;
                ny = y + my * units / 4.0;
            } else {
                nx = to_px(mx);
                ny = to_py(my);
            }
        } else if (c == 'A') {
            double n = st.number();
            if (n < 0 || n > 3) raise(5);
            degrees = n * 90.0;
            draw_angle_ = degrees;
            continue;
        } else if (c == 'T') {
            st.skip();
            if (st.pos >= commands.size() || std::toupper(static_cast<unsigned char>(commands[st.pos])) != 'A') {
                raise(5, "DRAW: TA expected");
            }
            ++st.pos;
            double n = st.number();
            if (n < -360 || n > 360) raise(5);
            degrees = n;
            draw_angle_ = degrees;
            continue;
        } else if (c == 'C') {
            colour = check_colour(static_cast<std::int64_t>(st.number()));
            continue;
        } else if (c == 'S') {
            double n = st.number();
            if (n < 0 || n > 255) raise(5);
            units = static_cast<int>(n);
            draw_scale_ = units;
            continue;
        } else if (c == 'P') {
            std::int64_t paint = static_cast<std::int64_t>(st.number());
            st.skip();
            if (st.pos >= commands.size() || commands[st.pos] != ',') raise(5, "DRAW P: ',' expected");
            ++st.pos;
            std::int64_t border = static_cast<std::int64_t>(st.number());
            paint_at(round_int(x), round_int(y), paint, {}, border);
            continue;
        } else {
            raise(5, std::format("DRAW: unknown command '{}'", c));
        }
        if (!blind) {
            int bit = 0;
            raw_line(s, round_int(x), round_int(y), round_int(nx), round_int(ny), pixel_value(colour), 0xFFFF, bit);
        }
        if (!back) {
            x = nx;
            y = ny;
        }
        blind = back = false;
    }
    last_x_ = from_px(x);
    last_y_ = from_py(y);
}

// ------------------------------------------------------- POINT, PMAP

std::int64_t Graphics::point(double x, double y) {
    Surface& s = surface();
    auto [px, py] = physical(x, y);
    if (!inside(px, py)) return -1;
    return read(s, px, py);
}

double Graphics::point_info(std::int64_t n) {
    require_active();
    switch (n) {
        case 0: return std::round(to_px(last_x_)) - (view_.relative ? view_.x1 : 0);
        case 1: return std::round(to_py(last_y_)) - (view_.relative ? view_.y1 : 0);
        case 2: return last_x_;
        case 3: return last_y_;
        default: raise(5);
    }
}

double Graphics::pmap(double value, std::int64_t n) {
    require_active();
    double ox = view_.relative ? view_.x1 : 0, oy = view_.relative ? view_.y1 : 0;
    switch (n) {
        case 0: return std::round(to_px(value)) - ox;
        case 1: return std::round(to_py(value)) - oy;
        case 2: return from_px(value + ox);
        case 3: return from_py(value + oy);
        default: raise(5);
    }
}

// ------------------------------------------------------- VIEW, WINDOW

void Graphics::view(bool screen, double x1, double y1, double x2, double y2, std::int64_t fill, std::int64_t border) {
    Surface& s = surface();
    int ax = round_int(x1), ay = round_int(y1), bx = round_int(x2), by = round_int(y2);
    if (ax > bx) std::swap(ax, bx);
    if (ay > by) std::swap(ay, by);
    if (ax < 0 || ay < 0 || bx >= s.width() || by >= s.height()) raise(5);
    view_ = {0, 0, s.width() - 1, s.height() - 1, false};
    if (border >= 0) {
        std::uint32_t value = pixel_value(border);
        int bit = 0;
        int l = ax - 1, t = ay - 1, r = bx + 1, b = by + 1;
        raw_line(s, l, t, r, t, value, 0xFFFF, bit);
        raw_line(s, r, t, r, b, value, 0xFFFF, bit);
        raw_line(s, r, b, l, b, value, 0xFFFF, bit);
        raw_line(s, l, b, l, t, value, 0xFFFF, bit);
    }
    view_ = {ax, ay, bx, by, !screen};
    if (fill >= 0) fill_rect(s, ax, ay, bx, by, pixel_value(fill));
    last_x_ = from_px((ax + bx) / 2.0);
    last_y_ = from_py((ay + by) / 2.0);
}

void Graphics::view_reset() {
    Surface& s = surface();
    view_ = {0, 0, s.width() - 1, s.height() - 1, false};
    last_x_ = from_px(s.width() / 2.0);
    last_y_ = from_py(s.height() / 2.0);
}

void Graphics::window(bool screen, double x1, double y1, double x2, double y2) {
    require_active();
    if (x1 == x2 || y1 == y2) raise(5);
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    window_ = {true, screen, x1, y1, x2, y2};
    last_x_ = (x1 + x2) / 2;
    last_y_ = (y1 + y2) / 2;
}

void Graphics::window_reset() {
    require_active();
    window_ = {};
    last_x_ = from_px((view_.x1 + view_.x2) / 2.0);
    last_y_ = from_py((view_.y1 + view_.y2) / 2.0);
}

// ------------------------------------------------------------ PALETTE

void Graphics::apply_palette(int attribute, Rgb rgb) {
    if (attribute >= 0 && static_cast<std::size_t>(attribute) < palette_.size()) palette_[static_cast<std::size_t>(attribute)] = rgb;
    for (auto& p : pages_) {
        p->refresh();
        p->set_palette(attribute, rgb);
    }
}

Rgb Graphics::mode_colour(std::int64_t colour) const {
    switch (mode_) {
        case -1:
            if (colour < 0 || colour > 0xFFFFFF) raise(5);
            return {static_cast<std::uint8_t>(colour >> 16), static_cast<std::uint8_t>(colour >> 8),
                    static_cast<std::uint8_t>(colour)};
        case 9:
            if (colour < 0 || colour > 63) raise(5);
            return ega64(colour);
        case 11:
        case 12:
        case 13: {
            if (colour < 0 || colour > 0x3F3F3F || (colour & 0xC0C0C0)) raise(5);
            return {dac(static_cast<int>(colour & 0x3F)), dac(static_cast<int>((colour >> 8) & 0x3F)),
                    dac(static_cast<int>((colour >> 16) & 0x3F))};
        }
        default:
            if (colour < 0 || colour > 15) raise(5);
            return kEga16[colour];
    }
}

void Graphics::palette(std::int64_t attribute, std::int64_t colour) {
    require_active();
    if (direct_) raise(5, "PALETTE needs a palette image");
    int limit = mode_ == -1 ? 256 : colours();
    if (attribute < 0 || attribute >= limit) raise(5);
    apply_palette(static_cast<int>(attribute), mode_colour(colour));
}

void Graphics::palette_reset() {
    require_active();
    if (mode_ == -1) return;  // an image's own palette has no defaults
    std::vector<Rgb> d = default_palette(mode_);
    for (std::size_t i = 0; i < d.size(); ++i) apply_palette(static_cast<int>(i), d[i]);
}

void Graphics::palette_using(std::span<const std::int64_t> colours_in) {
    require_active();
    if (direct_) raise(5, "PALETTE needs a palette image");
    int limit = mode_ == -1 ? 256 : colours();
    if (static_cast<int>(colours_in.size()) < limit) raise(5, "PALETTE USING: array too small");
    for (int i = 0; i < limit; ++i) {
        if (colours_in[static_cast<std::size_t>(i)] >= 0) apply_palette(i, mode_colour(colours_in[static_cast<std::size_t>(i)]));
    }
}

// ------------------------------------------------------------ GET, PUT

namespace {

void put_word(std::string& out, int v) {
    out += static_cast<char>(v & 0xFF);
    out += static_cast<char>((v >> 8) & 0xFF);
}

}  // namespace

std::string Graphics::get_image(double x1, double y1, bool step1, double x2, double y2, bool step2) {
    Surface& s = surface();
    auto [ax, ay] = resolve(x1, y1, step1);
    double bx = step2 ? ax + x2 : x2, by = step2 ? ay + y2 : y2;
    auto [p1x, p1y] = physical(ax, ay);
    auto [p2x, p2y] = physical(bx, by);
    if (p1x > p2x) std::swap(p1x, p2x);
    if (p1y > p2y) std::swap(p1y, p2y);
    if (!inside(p1x, p1y) || !inside(p2x, p2y)) raise(5);
    last_x_ = bx;
    last_y_ = by;
    int w = p2x - p1x + 1, h = p2y - p1y + 1;
    int bits = 8, planes = 1;
    if (direct_) {
        bits = 32;
    } else if (const ModeInfo* info = mode_info(mode_)) {
        bits = info->bits;
        planes = info->planes;
    }
    std::string out;
    put_word(out, w * bits);
    put_word(out, h);
    int row_bytes = (w * bits + 7) / 8;
    for (int y = p1y; y <= p2y; ++y) {
        for (int plane = 0; plane < planes; ++plane) {
            std::string row(static_cast<std::size_t>(row_bytes), '\0');
            for (int i = 0; i < w; ++i) {
                std::uint32_t v = static_cast<std::uint32_t>(read(s, p1x + i, y));
                if (bits == 32) {
                    for (int b = 0; b < 4; ++b) row[static_cast<std::size_t>(i * 4 + b)] = static_cast<char>((v >> (8 * b)) & 0xFF);
                    continue;
                }
                std::uint32_t part = planes > 1 ? (v >> plane) & 1 : v & ((1u << bits) - 1);
                int bitpos = i * bits;
                row[static_cast<std::size_t>(bitpos / 8)] |= static_cast<char>(part << (8 - bits - bitpos % 8));
            }
            out += row;
        }
    }
    return out;
}

void Graphics::put_image(double x, double y, bool step, std::string_view image, int verb) {
    Surface& s = surface();
    if (image.size() < 4) raise(5);
    auto word = [&](std::size_t at) {
        return static_cast<int>(static_cast<unsigned char>(image[at])) | (static_cast<int>(static_cast<unsigned char>(image[at + 1])) << 8);
    };
    int bits = 8, planes = 1;
    if (direct_) {
        bits = 32;
    } else if (const ModeInfo* info = mode_info(mode_)) {
        bits = info->bits;
        planes = info->planes;
    }
    int w = word(0) / bits, h = word(2);
    if (w <= 0 || h <= 0) raise(5);
    int row_bytes = (w * bits + 7) / 8;
    if (image.size() < 4 + static_cast<std::size_t>(row_bytes) * static_cast<std::size_t>(planes) * static_cast<std::size_t>(h)) raise(5);
    auto [lx, ly] = resolve(x, y, step);
    auto [px, py] = physical(lx, ly);
    if (!inside(px, py) || !inside(px + w - 1, py + h - 1)) raise(5);
    std::size_t at = 4;
    std::uint32_t all = direct_ ? 0xFFFFFFu : static_cast<std::uint32_t>(colours() - 1);
    for (int yy = 0; yy < h; ++yy) {
        std::vector<std::uint32_t> values(static_cast<std::size_t>(w), 0);
        for (int plane = 0; plane < planes; ++plane) {
            for (int i = 0; i < w; ++i) {
                if (bits == 32) {
                    std::uint32_t v = 0;
                    for (int b = 0; b < 4; ++b) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(image[at + static_cast<std::size_t>(i * 4 + b)])) << (8 * b);
                    values[static_cast<std::size_t>(i)] = v;
                    continue;
                }
                int bitpos = i * bits;
                unsigned byte = static_cast<unsigned char>(image[at + static_cast<std::size_t>(bitpos / 8)]);
                std::uint32_t part = (byte >> (8 - bits - bitpos % 8)) & ((1u << bits) - 1);
                values[static_cast<std::size_t>(i)] |= planes > 1 ? part << plane : part;
            }
            at += static_cast<std::size_t>(row_bytes);
        }
        for (int i = 0; i < w; ++i) {
            std::uint32_t src = values[static_cast<std::size_t>(i)];
            std::uint32_t dst = static_cast<std::uint32_t>(read(s, px + i, py + yy));
            std::uint32_t out = src;
            switch (verb) {
                case 0: out = src; break;
                case 1: out = ~src & all; break;
                case 2: out = src & dst; break;
                case 3: out = src | dst; break;
                default: out = src ^ dst; break;
            }
            s.set(px + i, py + yy, pixel_value(static_cast<std::int64_t>(out & (direct_ ? 0x7FFFFFFFu : all))));
        }
    }
    last_x_ = lx;
    last_y_ = ly;
}

void Graphics::pcopy(std::int64_t source, std::int64_t destination) {
    require_active();
    if (source < 0 || source >= page_count() || destination < 0 || destination >= page_count()) raise(5);
    if (source == destination) return;
    Surface& from = page(static_cast<int>(source));
    Surface& to = page(static_cast<int>(destination));
    from.refresh();
    to.refresh();
    for (int y = 0; y < from.height(); ++y) {
        for (int x = 0; x < from.width(); ++x) to.set(x, y, from.get(x, y));
    }
}

// ------------------------------------------------------------ arrays

std::size_t element_size(std::int64_t code) {
    switch (code) {
        case 2: return 2;
        case 4:
        case -4: return 4;
        case -8: return 8;
        default: raise(5);
    }
}

void append_element(std::string& out, std::int64_t code, std::int64_t i, double d) {
    std::uint64_t bits = 0;
    if (code == -4) {
        bits = std::bit_cast<std::uint32_t>(static_cast<float>(d));
    } else if (code == -8) {
        bits = std::bit_cast<std::uint64_t>(d);
    } else {
        bits = static_cast<std::uint64_t>(i);
    }
    std::size_t n = element_size(code);
    for (std::size_t k = 0; k < n; ++k) out.push_back(static_cast<char>((bits >> (8 * k)) & 0xFF));
}

Element element_at(std::string_view bytes, std::int64_t code, std::size_t n) {
    std::size_t size = element_size(code);
    std::uint64_t bits = 0;
    for (std::size_t k = 0; k < size; ++k) {
        std::size_t at = n * size + k;
        if (at < bytes.size()) bits |= std::uint64_t{static_cast<unsigned char>(bytes[at])} << (8 * k);
    }
    Element e;
    switch (code) {
        case 2: e.i = static_cast<std::int16_t>(bits); break;
        case 4: e.i = static_cast<std::int32_t>(bits); break;
        case -4: e.d = std::bit_cast<float>(static_cast<std::uint32_t>(bits)); break;
        default: e.d = std::bit_cast<double>(bits); break;
    }
    return e;
}

std::vector<std::int64_t> element_integers(std::string_view bytes, std::int64_t code) {
    std::size_t size = element_size(code);
    std::vector<std::int64_t> out;
    for (std::size_t n = 0; n * size < bytes.size(); ++n) {
        Element e = element_at(bytes, code, n);
        out.push_back(code < 0 ? static_cast<std::int64_t>(std::llround(e.d)) : e.i);
    }
    return out;
}

// ------------------------------------------------------------ IPRINT

void Graphics::text_position(bool has_position, double x, double y, bool step) {
    require_active();
    if (!has_position) return;
    double lx, ly;
    if (step) {
        lx = from_px(text_.x_) + x;
        ly = from_py(text_.y_) + y;
    } else {
        lx = x;
        ly = y;
    }
    auto [px, py] = physical(lx, ly);
    text_.origin_x_ = text_.x_ = px;
    text_.y_ = py;
    text_.column_ = 0;
}

void ImageText::write(std::string_view bytes) {
    Surface& s = g_.surface();
    int height = 16;
    if (const ModeInfo* info = mode_info(g_.mode_)) height = info->font;
    std::uint32_t value = g_.pixel_value(g_.fg_);
    for (char ch : bytes) {
        auto c = static_cast<unsigned char>(ch);
        if (c == '\n') {
            x_ = origin_x_;
            y_ += height;
            column_ = 0;
            continue;
        }
        if (c == '\r') {
            x_ = origin_x_;
            column_ = 0;
            continue;
        }
        auto rows = glyph(height, c);
        for (int row = 0; row < height; ++row) {
            std::uint8_t bits = rows[static_cast<std::size_t>(row)];
            for (int col = 0; col < 8; ++col) {
                if (bits & (0x80u >> col)) g_.plot(s, x_ + col, y_ + row, value);
            }
        }
        x_ += 8;
        ++column_;
    }
}

}  // namespace pasic::runtime
