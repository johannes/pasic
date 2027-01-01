// Graphics capability of the Zend host (designs/GRAPHICS.md): screen pages are
// GD images created by PHP's imagecreate(), and BASIC draws into their
// pixels directly. See graphics.hpp.
//
// PASIC does not link against libgd or the gd extension, so the extension
// loads without them. It looks up gd's one exported helper,
// php_gd_libgdimageptr_from_zval_p(), at run time, and reads and writes
// the image through a mirror of the head of libgd's gdImage struct, which
// has kept its layout since libgd 2.0. Before offering the capability the
// mirror is checked against images PHP made.

#include "zend/graphics.hpp"

#include "zend/interop.hpp"

import std;
import pasic.runtime;

namespace pasic::zend_host {

namespace {

namespace rt = pasic::runtime;

// The head of libgd's gdImage (gd.h); PASIC uses the fields up to tpixels.
struct GdImage {
    unsigned char** pixels;
    int sx;
    int sy;
    int colorsTotal;
    int red[256];
    int green[256];
    int blue[256];
    int open[256];
    int transparent;
    int* polyInts;
    int polyAllocated;
    GdImage* brush;
    GdImage* tile;
    int brushColorMap[256];
    int tileColorMap[256];
    int styleLength;
    int stylePos;
    int* style;
    int interlace;
    int thick;
    int alpha[256];
    int trueColor;
    int** tpixels;
};

using FromZval = GdImage* (*)(zval*);
FromZval from_zval = nullptr;
std::optional<bool> layout_ok;  // checked at the first compile

void throw_error(int code, std::string detail = {}) {
    std::string message(rt::error_message(code));
    if (!detail.empty()) message += ": " + detail;
    zend_throw_exception(error_class, message.c_str(), code);
}

bool is_gd_image(zval* z) {
    return Z_TYPE_P(z) == IS_OBJECT && zend_string_equals_literal(Z_OBJCE_P(z)->name, "GdImage");
}

GdImage* image_of(zval* z) { return is_gd_image(z) && from_zval ? from_zval(z) : nullptr; }

// Calls the PHP function `name`; false if it failed or threw.
bool call_php(const char* name, zval* result, std::initializer_list<zval> args) {
    zval fn;
    ZVAL_STRING(&fn, name);
    std::vector<zval> params(args);
    zend_result r = call_user_function(nullptr, nullptr, &fn, result, static_cast<std::uint32_t>(params.size()),
                                       params.data());
    zval_ptr_dtor(&fn);
    if (r != SUCCESS || EG(exception)) {
        zval_ptr_dtor(result);
        ZVAL_UNDEF(result);
        return false;
    }
    return true;
}

zval long_zval(zend_long v) {
    zval z;
    ZVAL_LONG(&z, v);
    return z;
}

// A new image: imagecreate() or imagecreatetruecolor().
bool create_image(zval* out, int width, int height, bool true_colour) {
    return call_php(true_colour ? "imagecreatetruecolor" : "imagecreate", out,
                    {long_zval(width), long_zval(height)}) &&
           is_gd_image(out);
}

bool check_layout() {
    if (!from_zval) return false;
    bool ok = false;
    zval img, ret;
    ZVAL_UNDEF(&img);
    if (create_image(&img, 3, 2, false)) {
        GdImage* im = image_of(&img);
        ok = im && im->sx == 3 && im->sy == 2 && im->trueColor == 0 && im->pixels && im->colorsTotal == 0;
        ok = ok && call_php("imagecolorallocate", &ret, {img, long_zval(1), long_zval(2), long_zval(3)});
        zval_ptr_dtor(&ret);
        ok = ok && call_php("imagecolorallocate", &ret, {img, long_zval(4), long_zval(5), long_zval(6)});
        zval_ptr_dtor(&ret);
        ok = ok && call_php("imagesetpixel", &ret, {img, long_zval(2), long_zval(1), long_zval(1)});
        zval_ptr_dtor(&ret);
        ok = ok && im->colorsTotal == 2 && im->red[0] == 1 && im->green[0] == 2 && im->blue[0] == 3 && im->red[1] == 4 &&
             im->green[1] == 5 && im->blue[1] == 6 && im->pixels[1][2] == 1 && im->pixels[0][0] == 0;
    }
    zval_ptr_dtor(&img);
    ZVAL_UNDEF(&img);
    if (ok && create_image(&img, 3, 2, true)) {
        GdImage* im = image_of(&img);
        ok = im && im->sx == 3 && im->sy == 2 && im->trueColor == 1 && im->tpixels;
        ok = ok && call_php("imagesetpixel", &ret, {img, long_zval(2), long_zval(1), long_zval(0x123456)});
        zval_ptr_dtor(&ret);
        ok = ok && im->tpixels[1][2] == 0x123456;
    } else {
        ok = false;
    }
    zval_ptr_dtor(&img);
    if (EG(exception)) zend_clear_exception();
    return ok;
}

// A GD image as a drawing surface. It holds a reference to the GdImage
// object; PHP code may draw into the same image between statements.
class GdSurface final : public rt::Surface {
public:
    explicit GdSurface(zval* image) {
        ZVAL_COPY(&image_, image);
        refresh();
    }
    ~GdSurface() override { zval_ptr_dtor(&image_); }
    GdSurface(const GdSurface&) = delete;
    GdSurface& operator=(const GdSurface&) = delete;

    zval* image() { return &image_; }

    int width() const override { return im_->sx; }
    int height() const override { return im_->sy; }
    bool true_colour() const override { return im_->trueColor != 0; }
    std::uint32_t get(int x, int y) const override {
        if (im_->trueColor) return static_cast<std::uint32_t>(im_->tpixels[y][x]);
        return im_->pixels[y][x];
    }
    void set(int x, int y, std::uint32_t colour) override {
        if (im_->trueColor) {
            im_->tpixels[y][x] = static_cast<int>(colour);
        } else {
            im_->pixels[y][x] = static_cast<unsigned char>(colour);
        }
    }
    void fill_span(int x1, int x2, int y, std::uint32_t colour) override {
        if (im_->trueColor) {
            std::fill(im_->tpixels[y] + x1, im_->tpixels[y] + x2 + 1, static_cast<int>(colour));
        } else {
            std::memset(im_->pixels[y] + x1, static_cast<unsigned char>(colour), static_cast<std::size_t>(x2 - x1 + 1));
        }
    }
    int palette_size() const override { return im_->trueColor ? 0 : im_->colorsTotal; }
    rt::Rgb palette(int i) const override {
        return {static_cast<std::uint8_t>(im_->red[i]), static_cast<std::uint8_t>(im_->green[i]),
                static_cast<std::uint8_t>(im_->blue[i])};
    }
    void set_palette(int i, rt::Rgb rgb) override {
        im_->red[i] = rgb.r;
        im_->green[i] = rgb.g;
        im_->blue[i] = rgb.b;
        im_->alpha[i] = 0;
        im_->open[i] = 0;
        im_->colorsTotal = std::max(im_->colorsTotal, i + 1);
    }
    void refresh() override {
        GdImage* im = image_of(&image_);
        if (!im) rt::raise(5, "the GD image is gone");
        if (im_ && (im->trueColor != 0) != (im_->trueColor != 0)) {
            rt::raise(5, "the GD image changed between palette and true colour");
        }
        im_ = im;
    }

private:
    zval image_;
    GdImage* im_ = nullptr;
};

std::unique_ptr<rt::Graphics> the_screen;

}  // namespace

void graphics_startup() {
    auto* module = static_cast<zend_module_entry*>(zend_hash_str_find_ptr(&module_registry, "gd", 2));
    if (!module) return;
    void* sym = nullptr;
    if (module->handle) sym = DL_FETCH_SYMBOL(module->handle, "php_gd_libgdimageptr_from_zval_p");
#ifdef RTLD_DEFAULT
    if (!sym) sym = DL_FETCH_SYMBOL(RTLD_DEFAULT, "php_gd_libgdimageptr_from_zval_p");
#endif
    from_zval = reinterpret_cast<FromZval>(sym);
}

bool graphics_capability() {
    if (!layout_ok) layout_ok = check_layout();
    return *layout_ok;
}

void graphics_request_end() { the_screen.reset(); }

rt::Graphics& graphics() {
    if (!graphics_capability()) rt::raise(73, "graphics need the PHP gd extension");
    if (!the_screen) {
        the_screen = std::make_unique<rt::Graphics>([](int width, int height) -> std::unique_ptr<rt::Surface> {
            zval img;
            ZVAL_UNDEF(&img);
            if (!create_image(&img, width, height, false)) {
                zval_ptr_dtor(&img);
                rt::raise(7, "imagecreate() failed");
            }
            auto s = std::make_unique<GdSurface>(&img);
            zval_ptr_dtor(&img);
            return s;
        });
    }
    return *the_screen;
}

bool graphics_active() { return the_screen && the_screen->active(); }

// --------------------------------------------- runtime helper functions

namespace {

#define GFX_FUNCTION(name) static PHP_FUNCTION(pasic_rt_##name)
#define GUARD_BEGIN try {
#define GUARD_END                         \
    }                                     \
    catch (const rt::BasicError& e) {     \
        throw_error(e.code, e.detail);    \
        RETURN_THROWS();                  \
    }
#define ARGS(...) \
    if (zend_parse_parameters(ZEND_NUM_ARGS(), __VA_ARGS__) == FAILURE) RETURN_THROWS()

std::string_view sv(zend_string* s) { return {ZSTR_VAL(s), ZSTR_LEN(s)}; }

GFX_FUNCTION(screen_image) {
    zval* image;
    ARGS("z", &image);
    ZVAL_DEREF(image);
    GUARD_BEGIN
    rt::Graphics& g = graphics();
    if (!is_gd_image(image)) rt::raise(13, "SCREEN IMAGE needs a GdImage");
    g.attach(std::make_unique<GdSurface>(image));
    GUARD_END
}
GFX_FUNCTION(image) {
    zend_long page;
    ARGS("l", &page);
    GUARD_BEGIN
    rt::Graphics& g = graphics();
    rt::Surface& s = g.page(page < 0 ? g.active_page() : static_cast<int>(page));
    RETURN_COPY(static_cast<GdSurface&>(s).image());
    GUARD_END
}
GFX_FUNCTION(pset) {
    double x, y;
    bool step, preset;
    zend_long colour;
    ARGS("ddblb", &x, &y, &step, &colour, &preset);
    GUARD_BEGIN graphics().pset(x, y, step, colour, preset); GUARD_END
}
GFX_FUNCTION(line) {
    bool has_start, step1, step2;
    double x1, y1, x2, y2;
    zend_long colour, box, style;
    ARGS("bddbddblll", &has_start, &x1, &y1, &step1, &x2, &y2, &step2, &colour, &box, &style);
    GUARD_BEGIN graphics().line(has_start, x1, y1, step1, x2, y2, step2, colour, static_cast<int>(box), style); GUARD_END
}
GFX_FUNCTION(circle) {
    double x, y, r, start, end, aspect;
    bool step;
    zend_long colour;
    ARGS("ddbdlddd", &x, &y, &step, &r, &colour, &start, &end, &aspect);
    GUARD_BEGIN graphics().circle(x, y, step, r, colour, start, end, aspect); GUARD_END
}
GFX_FUNCTION(paint) {
    double x, y;
    bool step;
    zend_long colour, border;
    zend_string* tile;
    ARGS("ddblSl", &x, &y, &step, &colour, &tile, &border);
    GUARD_BEGIN graphics().paint(x, y, step, colour, sv(tile), border); GUARD_END
}
GFX_FUNCTION(draw) {
    zend_string* commands;
    ARGS("S", &commands);
    GUARD_BEGIN graphics().draw(sv(commands)); GUARD_END
}
GFX_FUNCTION(point) {
    double x, y;
    ARGS("dd", &x, &y);
    GUARD_BEGIN RETURN_LONG(graphics().point(x, y)); GUARD_END
}
GFX_FUNCTION(point_info) {
    zend_long n;
    ARGS("l", &n);
    GUARD_BEGIN RETURN_DOUBLE(graphics().point_info(n)); GUARD_END
}
GFX_FUNCTION(pmap) {
    double v;
    zend_long n;
    ARGS("dl", &v, &n);
    GUARD_BEGIN RETURN_DOUBLE(graphics().pmap(v, n)); GUARD_END
}
GFX_FUNCTION(view) {
    bool screen;
    double x1, y1, x2, y2;
    zend_long fill, border;
    ARGS("bddddll", &screen, &x1, &y1, &x2, &y2, &fill, &border);
    GUARD_BEGIN graphics().view(screen, x1, y1, x2, y2, fill, border); GUARD_END
}
GFX_FUNCTION(view_reset) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN graphics().view_reset(); GUARD_END
}
GFX_FUNCTION(window) {
    bool screen;
    double x1, y1, x2, y2;
    ARGS("bdddd", &screen, &x1, &y1, &x2, &y2);
    GUARD_BEGIN graphics().window(screen, x1, y1, x2, y2); GUARD_END
}
GFX_FUNCTION(window_reset) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN graphics().window_reset(); GUARD_END
}
GFX_FUNCTION(palette) {
    zend_long attribute, colour;
    ARGS("ll", &attribute, &colour);
    GUARD_BEGIN graphics().palette(attribute, colour); GUARD_END
}
GFX_FUNCTION(palette_reset) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN graphics().palette_reset(); GUARD_END
}
GFX_FUNCTION(palette_using) {
    zend_string* bytes;
    zend_long code;
    ARGS("Sl", &bytes, &code);
    GUARD_BEGIN graphics().palette_using(rt::element_integers(sv(bytes), code)); GUARD_END
}
GFX_FUNCTION(graphics_get) {
    double x1, y1, x2, y2;
    bool step1, step2;
    ARGS("ddbddb", &x1, &y1, &step1, &x2, &y2, &step2);
    GUARD_BEGIN
    std::string image = graphics().get_image(x1, y1, step1, x2, y2, step2);
    RETURN_STRINGL(image.data(), image.size());
    GUARD_END
}
GFX_FUNCTION(graphics_put) {
    double x, y;
    bool step;
    zend_string* image;
    zend_long verb;
    ARGS("ddbSl", &x, &y, &step, &image, &verb);
    GUARD_BEGIN graphics().put_image(x, y, step, sv(image), static_cast<int>(verb)); GUARD_END
}
GFX_FUNCTION(pcopy) {
    zend_long source, destination;
    ARGS("ll", &source, &destination);
    GUARD_BEGIN graphics().pcopy(source, destination); GUARD_END
}
GFX_FUNCTION(text_position) {
    bool has_position, step;
    double x, y;
    ARGS("bddb", &has_position, &x, &y, &step);
    GUARD_BEGIN graphics().text_position(has_position, x, y, step); GUARD_END
}

// The elements of a BASIC array (key 0: bounds, then 1, 2, ...) from `key`
// on, as bytes.
GFX_FUNCTION(array_bytes) {
    zval* arr;
    zend_long key, code;
    ARGS("zll", &arr, &key, &code);
    ZVAL_DEREF(arr);
    GUARD_BEGIN
    if (Z_TYPE_P(arr) != IS_ARRAY) rt::raise(9);
    std::string out;
    for (zend_long k = key;; ++k) {
        zval* e = zend_hash_index_find(Z_ARRVAL_P(arr), k);
        if (!e) break;
        rt::append_element(out, code, code > 0 ? zval_get_long(e) : 0, code < 0 ? zval_get_double(e) : 0.0);
    }
    RETURN_STRINGL(out.data(), out.size());
    GUARD_END
}
GFX_FUNCTION(array_from_bytes) {
    zval* arr;
    zend_long key, code;
    zend_string* bytes;
    ARGS("zllS", &arr, &key, &code, &bytes);
    ZVAL_DEREF(arr);
    GUARD_BEGIN
    if (Z_TYPE_P(arr) != IS_ARRAY) rt::raise(9);
    std::size_t size = rt::element_size(code);
    std::size_t count = (ZSTR_LEN(bytes) + size - 1) / size;
    ZVAL_COPY(return_value, arr);
    SEPARATE_ARRAY(return_value);
    HashTable* ht = Z_ARRVAL_P(return_value);
    for (std::size_t n = 0; n < count; ++n) {
        auto k = static_cast<zend_long>(key + static_cast<zend_long>(n));
        if (!zend_hash_index_find(ht, k)) {
            zval_ptr_dtor(return_value);
            ZVAL_NULL(return_value);
            rt::raise(5, "GET: the array is too small for the image");
        }
        rt::Element e = rt::element_at(sv(bytes), code, n);
        zval v;
        if (code > 0) {
            ZVAL_LONG(&v, e.i);
        } else {
            ZVAL_DOUBLE(&v, e.d);
        }
        zend_hash_index_update(ht, k, &v);
    }
    GUARD_END
}

ZEND_BEGIN_ARG_INFO_EX(arginfo_pasic_graphics, 0, 0, 0)
    ZEND_ARG_VARIADIC_INFO(0, args)
ZEND_END_ARG_INFO()

}  // namespace

#define GFX_ENTRY(name) ZEND_NS_FALIAS("PASIC\\Runtime", name, pasic_rt_##name, arginfo_pasic_graphics)

const zend_function_entry graphics_functions[] = {
    GFX_ENTRY(screen_image) GFX_ENTRY(image) GFX_ENTRY(pset) GFX_ENTRY(line) GFX_ENTRY(circle) GFX_ENTRY(paint)
    GFX_ENTRY(draw) GFX_ENTRY(point) GFX_ENTRY(point_info) GFX_ENTRY(pmap) GFX_ENTRY(view) GFX_ENTRY(view_reset)
    GFX_ENTRY(window) GFX_ENTRY(window_reset) GFX_ENTRY(palette) GFX_ENTRY(palette_reset) GFX_ENTRY(palette_using)
    GFX_ENTRY(graphics_get) GFX_ENTRY(graphics_put) GFX_ENTRY(pcopy) GFX_ENTRY(text_position)
    GFX_ENTRY(array_bytes) GFX_ENTRY(array_from_bytes)
    PHP_FE_END
};

}  // namespace pasic::zend_host
