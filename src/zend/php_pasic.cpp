// PASIC PHP extension: module registration, .bas compilation hook, and the
// PHP host for the runtime library (DESIGN.md sections 3.5 and 20.1).
//
// Integration strategy (open decision #2, minimal version): PASIC hooks
// zend_compile_file and handles files ending in ".bas"; everything else goes
// to the previous handler (normally PHP, or opcache). So `php prog.bas`,
// `include "prog.bas"`, and require/include_once all work.
//
// Host services:
//  - output: PHP's output layer;
//  - files: PHP streams (so stream wrappers, open_basedir, and friends
//    apply), plugged into the runtime's StreamOpener;
//  - console (CLI only): terminal or snapshot rendering, keyboard, printer
//    device (pasic.lpt1), emulated DOS memory;
//  - graphics (with the gd extension): GD images (graphics.cpp).

#include <sys/file.h>
#include <unistd.h>

#include "zend/php_includes.hpp"
#include "zend/zend_backend.hpp"
#include "zend/interop.hpp"
#include "zend/records.hpp"
#include "zend/graphics.hpp"
#include "SAPI.h"
#include "main/php_streams.h"
#include "main/php_output.h"

import std;

import pasic.audio;
import pasic.runtime;

extern "C" {
}

#define PHP_PASIC_VERSION "0.4.0"

namespace rt = pasic::runtime;

namespace {

void release_ref(zend_reference* ref) {
    if (GC_DELREF(ref) == 0) {
        zval_ptr_dtor(&ref->val);
        efree_size(ref, sizeof(zend_reference));
    }
}

struct FieldBinding {
    zend_reference* ref;
    std::int64_t offset;
    std::int64_t width;
};

class PhpOutput final : public rt::OutputSink {
public:
    void write(std::string_view bytes) override { php_output_write(bytes.data(), bytes.size()); }
};

// A runtime Stream over a php_stream.
class PhpStream final : public rt::Stream {
public:
    explicit PhpStream(php_stream* s) : s_(s) {}
    ~PhpStream() override { php_stream_close(s_); }
    std::size_t read(char* buf, std::size_t n) override {
        ssize_t r = php_stream_read(s_, buf, n);
        return r > 0 ? static_cast<std::size_t>(r) : 0;
    }
    void write(std::string_view bytes) override {
        ssize_t w = php_stream_write(s_, bytes.data(), bytes.size());
        if (w < 0 || static_cast<std::size_t>(w) != bytes.size()) rt::raise(57);
    }
    void seek(std::int64_t pos) override {
        if (php_stream_seek(s_, static_cast<zend_off_t>(pos), SEEK_SET) != 0) rt::raise(57);
    }
    std::int64_t tell() override { return php_stream_tell(s_); }
    bool lock(bool exclusive) override {
        if (!php_stream_supports_lock(s_)) return true;  // no locking on this stream: nothing to conflict with
        return php_stream_lock(s_, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0;
    }
    void unlock() override {
        if (php_stream_supports_lock(s_)) php_stream_lock(s_, LOCK_UN);
    }
    std::int64_t handle() override {
        int fd = -1;
        if (php_stream_can_cast(s_, PHP_STREAM_AS_FD) == SUCCESS &&
            php_stream_cast(s_, PHP_STREAM_AS_FD, reinterpret_cast<void**>(&fd), 0) == SUCCESS) {
            return fd;
        }
        return -1;
    }
    std::int64_t size() override {
        php_stream_statbuf ssb;
        php_stream_flush(s_);
        if (php_stream_stat(s_, &ssb) == 0) return ssb.sb.st_size;
        zend_off_t here = php_stream_tell(s_);
        php_stream_seek(s_, 0, SEEK_END);
        zend_off_t end = php_stream_tell(s_);
        php_stream_seek(s_, here, SEEK_SET);
        return end;
    }

private:
    php_stream* s_;
};

// The runtime's StreamOpener for the Zend host: files are PHP streams.
std::unique_ptr<rt::Stream> open_php_stream(const std::string& path, rt::FileMode mode, rt::FileAccess access) {
    const char* m = "rb";
    switch (mode) {
        case rt::FileMode::Input: m = "rb"; break;
        case rt::FileMode::Output: m = "wb"; break;
        case rt::FileMode::Append: m = "ab"; break;
        case rt::FileMode::Random:
        case rt::FileMode::Binary:
            m = access == rt::FileAccess::Read ? "rb" : access == rt::FileAccess::Write ? "cb" : "c+b";
            break;
    }
    php_stream* s = php_stream_open_wrapper(path.c_str(), m, 0, nullptr);
    if (!s) rt::raise(mode == rt::FileMode::Input || access == rt::FileAccess::Read ? 53 : 75, path);
    return std::make_unique<PhpStream>(s);
}

// A sink writing to a stream (the printer).
class StreamSink final : public rt::OutputSink {
public:
    explicit StreamSink(std::unique_ptr<rt::Stream> s) : s_(std::move(s)) {}
    void write(std::string_view bytes) override { s_->write(bytes); }

private:
    std::unique_ptr<rt::Stream> s_;
};

struct HostState {
    PhpOutput php_out;
    rt::StreamOutput screen{&php_out};
    std::unique_ptr<rt::Console> console;
    rt::KeyDecoder keys;
    bool stdin_eof = false;
    // Snapshot mode emulates typing: a key is delivered only after the
    // program polled an empty keyboard twice, so loops that clear the
    // keyboard buffer do not swallow keys typed ahead in the input.
    int empty_polls = 0;
    std::unique_ptr<StreamSink> printer_sink;
    rt::StreamOutput printer{nullptr, 80};
    rt::UsingFormatter using_;
    rt::DataReader data;
    rt::FileTable files{open_php_stream};
    std::map<std::int64_t, std::vector<FieldBinding>> fields;
    std::unique_ptr<rt::DosMemory> dos;
    std::unique_ptr<rt::Speaker> speaker;
    bool audible = false;  // speaker goes to a device or a WAV file
    std::optional<rt::InputFields> input;
    std::mt19937 rng{327680};
    double last_rnd = 0.0;

    // ON ERROR
    std::string handler;  // lower-case function name, "" if none
    std::int64_t handler_entry = 0;
    bool in_handler = false;
    std::int64_t err = 0;
    std::int64_t erl = 0;
    std::string err_description;

    bool trace = false;  // TRON

    ~HostState() {
        for (auto& [file, list] : fields) {
            for (auto& b : list) release_ref(b.ref);
        }
    }
};

zend_class_entry* pasic_error_ce = nullptr;

}  // namespace

ZEND_BEGIN_MODULE_GLOBALS(pasic)
    HostState* state;
    char* console;
    char* lpt1;
    char* audio;
ZEND_END_MODULE_GLOBALS(pasic)

ZEND_DECLARE_MODULE_GLOBALS(pasic)
#define PASIC_G(v) ZEND_MODULE_GLOBALS_ACCESSOR(pasic, v)

namespace {

zend_op_array* (*previous_compile_file)(zend_file_handle* file_handle, int type) = nullptr;
void (*previous_error_cb)(int, zend_string*, const uint32_t, zend_string*) = nullptr;

HostState& state() { return *PASIC_G(state); }

bool is_cli() { return sapi_module.name && std::strcmp(sapi_module.name, "cli") == 0; }

bool console_capability() { return is_cli() && PASIC_G(console) && std::strcmp(PASIC_G(console), "off") != 0; }

rt::Console::Mode console_mode() {
    std::string_view m = PASIC_G(console) ? PASIC_G(console) : "auto";
    if (m == "ansi") return rt::Console::Mode::Ansi;
    if (m == "snapshot") return rt::Console::Mode::Snapshot;
    return rt::terminal::is_tty(1) ? rt::Console::Mode::Ansi : rt::Console::Mode::Snapshot;
}

rt::Console& console() {
    HostState& s = state();
    if (!s.console) {
        rt::Console::Mode mode = console_mode();
        if (mode == rt::Console::Mode::Ansi) {
            php_output_flush_all();
            rt::terminal::enter(rt::Console::enter_sequence(), rt::Console::leave_sequence());
        }
        s.console = std::make_unique<rt::Console>(s.php_out, mode);
    }
    return *s.console;
}

std::string key_name(std::string_view key) {
    static const std::map<char, std::string_view> scans = {
        {'H', "Up"}, {'P', "Down"}, {'K', "Left"}, {'M', "Right"}, {'G', "Home"}, {'O', "End"},
        {'I', "PgUp"}, {'Q', "PgDn"}, {'R', "Ins"}, {'S', "Del"}, {';', "F1"}, {'<', "F2"},
        {'=', "F3"}, {'>', "F4"}, {'?', "F5"}, {'@', "F6"}, {'A', "F7"}, {'B', "F8"},
        {'C', "F9"}, {'D', "F10"}, {'\x0F', "Shift-Tab"},
    };
    if (key.size() == 2 && key[0] == '\0') {
        auto it = scans.find(key[1]);
        return it != scans.end() ? std::string(it->second) : "scan " + std::to_string(key[1]);
    }
    if (key.size() != 1) return "?";
    auto c = static_cast<unsigned char>(key[0]);
    switch (c) {
        case 13: return "Enter";
        case 27: return "Esc";
        case 8: return "Backspace";
        case 9: return "Tab";
        case ' ': return "Space";
        default: break;
    }
    if (c < 32) return "Ctrl-" + std::string(1, static_cast<char>(c + 64));
    return "\"" + std::string(rt::cp437_to_utf8(c)) + "\"";
}

void snapshot(std::string_view label) {
    HostState& s = state();
    if (!s.console || s.console->mode() != rt::Console::Mode::Snapshot || !s.console->dirty()) return;
    std::string text = "=== screen " + std::string(label) + " ===\n" + s.console->snapshot();
    s.php_out.write(text);
    s.console->clear_dirty();
}

void shutdown_console() {
    HostState* s = PASIC_G(state);
    if (!s || !s->console) return;
    s->console->flush();
    snapshot("at end");
    rt::terminal::restore();
}

// PLAY, SOUND, BEEP. pasic.audio selects where sound goes:
//   auto    the audio device when the console renders to a terminal
//   device  the audio device (warning and silence if there is none)
//   off     no sound
//   *.wav   a WAV file written at the end of the request
// Music takes real time (foreground PLAY waits) only when the console
// renders to a terminal; in snapshot mode it finishes instantly.
rt::Speaker& speaker() {
    HostState& s = state();
    if (s.speaker) return *s.speaker;
    bool realtime = console_mode() == rt::Console::Mode::Ansi;
    std::string_view setting = PASIC_G(audio) ? PASIC_G(audio) : "auto";
    std::unique_ptr<rt::AudioSink> sink;
    if (setting.size() > 4 && setting.ends_with(".wav")) {
        std::string path(setting);
        sink = rt::make_wav_sink([path](std::string_view bytes) {
            php_stream* st = php_stream_open_wrapper(const_cast<char*>(path.c_str()), "wb", REPORT_ERRORS, nullptr);
            if (!st) return;
            php_stream_write(st, bytes.data(), bytes.size());
            php_stream_close(st);
        });
        s.audible = true;
    } else if (setting == "device" || (setting == "auto" && realtime)) {
        std::string error;
        sink = rt::open_audio_device(error);
        if (sink) {
            s.audible = true;
        } else if (setting == "device") {
            php_error_docref(nullptr, E_WARNING, "pasic.audio: no audio device: %s", error.c_str());
        }
    }
    if (!sink) sink = rt::make_silent_sink(realtime);
    s.speaker = std::make_unique<rt::Speaker>(std::move(sink), [](double seconds) {
        HostState& st = state();
        if (st.console) st.console->flush();
        php_output_flush_all();
        usleep(static_cast<useconds_t>(seconds * 1e6));
    });
    return *s.speaker;
}

void shutdown_speaker() {
    HostState* s = PASIC_G(state);
    if (!s || !s->speaker) return;
    s->speaker->stop();
    s->speaker.reset();  // closes the device; a WAV sink writes its file
}

// Reads keyboard input into the decoder; false at end of input.
bool poll_keys(int timeout_ms) {
    HostState& s = state();
    if (s.stdin_eof) return false;
    std::string bytes;
    if (!rt::terminal::read(bytes, timeout_ms)) {
        s.stdin_eof = true;
        s.keys.feed("", true);
        return !s.keys.empty();
    }
    s.keys.feed(bytes, false);
    if (s.keys.pending()) {
        // Wait briefly for the rest of an escape sequence; a lone ESC is
        // the Escape key.
        std::string more;
        if (!rt::terminal::read(more, 25)) s.stdin_eof = true;
        s.keys.feed(more, false);
        if (s.keys.pending()) s.keys.feed("", true);
    }
    return true;
}

// INKEY$; at the end of piped input the program ends.
std::string inkey() {
    HostState& s = state();
    rt::Console& con = console();
    con.flush();
    bool snap = con.mode() == rt::Console::Mode::Snapshot;
    if (snap && s.empty_polls < 2) {
        ++s.empty_polls;
        return {};
    }
    if (s.keys.empty()) poll_keys(10);
    if (s.keys.empty()) {
        if (s.stdin_eof) {
            shutdown_console();
            zend_throw_unwind_exit();
        }
        return {};
    }
    std::string key = s.keys.pop();
    if (snap) {
        snapshot("key " + key_name(key));
        s.empty_polls = 0;
    }
    return key;
}

// Blocking key read for INPUT; empty at end of input.
std::string wait_key() {
    HostState& s = state();
    for (;;) {
        if (!s.keys.empty()) {
            std::string key = s.keys.pop();
            if (s.console) snapshot("key " + key_name(key));
            return key;
        }
        if (s.console) s.console->flush();
        if (!poll_keys(100) && s.keys.empty()) return {};
    }
}

// A line from the keyboard: edited on the console, or read from stdin.
std::string keyboard_line() {
    HostState& s = state();
    if (s.console) {
        rt::Console& con = *s.console;
        std::string line;
        for (;;) {
            std::string key = wait_key();
            if (key.empty()) {
                if (line.empty()) rt::raise(62);
                break;
            }
            if (key == "\r") break;
            if (key == "\b") {
                if (!line.empty()) {
                    line.pop_back();
                    con.locate(con.csrlin(), std::max<std::int64_t>(1, con.pos() - 1), -1);
                    con.write(" ");
                    con.locate(con.csrlin(), std::max<std::int64_t>(1, con.pos() - 1), -1);
                }
                continue;
            }
            if (key.size() == 1 && static_cast<unsigned char>(key[0]) >= 32) {
                line += key;
                con.write(key);
            }
        }
        con.write("\n");
        return line;
    }
    php_output_flush_all();
    std::string line;
    char c;
    bool any = false;
    while (::read(0, &c, 1) == 1) {
        any = true;
        if (c == '\n') break;
        line += c;
    }
    if (!any) rt::raise(62);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    s.screen.write("\r");  // the echoed line ended; column back to 0
    return line;
}

rt::TextOutput& output(zend_long chan) {
    HostState& s = state();
    if (chan == 0) {
        if (s.console) return *s.console;
        return s.screen;
    }
    if (chan == -1) {
        if (!s.printer_sink) {
            const char* path = PASIC_G(lpt1);
            if (!path || !*path) rt::raise(25, "no printer (set pasic.lpt1)");
            php_stream* st = php_stream_open_wrapper(const_cast<char*>(path), "ab", 0, nullptr);
            if (!st) rt::raise(25, path);
            s.printer_sink = std::make_unique<StreamSink>(std::make_unique<PhpStream>(st));
            s.printer.set_sink(s.printer_sink.get());
        }
        return s.printer;
    }
    if (chan == -2) return pasic::zend_host::graphics().text();
    return s.files.get(chan);
}

void throw_basic_error(const rt::BasicError& e) {
    std::string message(rt::error_message(e.code));
    if (!e.detail.empty()) message += ": " + e.detail;
    zend_throw_exception(pasic_error_ce, message.c_str(), e.code);
}

zval* deref(zval* z) {
    ZVAL_DEREF(z);
    return z;
}

void set_string(zval* target, std::string_view s) {
    zval tmp;
    ZVAL_STRINGL(&tmp, s.data(), s.size());
    zend_assign_to_variable(target, &tmp, IS_TMP_VAR, false);
}

// Copies the record buffer of a file into its FIELD variables.
void refresh_fields(std::int64_t number) {
    HostState& s = state();
    auto it = s.fields.find(number);
    if (it == s.fields.end()) return;
    const std::string& buf = s.files.get(number).buffer();
    for (const FieldBinding& b : it->second) {
        zval* z = &b.ref->val;
        zval old;
        ZVAL_COPY_VALUE(&old, z);
        ZVAL_STRINGL(z, buf.data() + b.offset, static_cast<std::size_t>(b.width));
        zval_ptr_dtor(&old);
    }
}

void release_fields(std::int64_t number) {
    HostState& s = state();
    for (auto it = s.fields.begin(); it != s.fields.end();) {
        if (number == 0 || it->first == number) {
            for (auto& b : it->second) release_ref(b.ref);
            it = s.fields.erase(it);
        } else {
            ++it;
        }
    }
}

std::string_view sv(zend_string* s) { return {ZSTR_VAL(s), ZSTR_LEN(s)}; }

// Builds the record value described by a spec ("NAME=s20,N=i,R=(...)").
rt::DosMemory& dos() {
    auto& d = state().dos;
    if (!d) d = std::make_unique<rt::DosMemory>();
    return *d;
}

}  // namespace

// --------------------------------------------- runtime helper functions
// Called by generated code (zend_backend.cpp: runtime_function_name).
// They are internal to PASIC and may change without notice.

ZEND_BEGIN_ARG_INFO_EX(arginfo_pasic_any, 0, 0, 0)
    ZEND_ARG_VARIADIC_INFO(0, args)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_INFO_EX(arginfo_pasic_field, 0, 0, 4)
    ZEND_ARG_INFO(0, number)
    ZEND_ARG_INFO(0, offset)
    ZEND_ARG_INFO(0, width)
    ZEND_ARG_INFO(1, var)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_INFO_EX(arginfo_pasic_lset, 0, 0, 2)
    ZEND_ARG_INFO(1, var)
    ZEND_ARG_INFO(0, value)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_pasic_version, 0, 0, IS_STRING, 0)
ZEND_END_ARG_INFO()

#define RT_FUNCTION(name) static PHP_FUNCTION(pasic_rt_##name)
#define GUARD_BEGIN try {
#define GUARD_END                         \
    }                                     \
    catch (const rt::BasicError& e) {     \
        throw_basic_error(e);             \
        RETURN_THROWS();                  \
    }
#define RETURN_STD_STRING(s)                  \
    do {                                      \
        std::string r_ = (s);                 \
        RETURN_STRINGL(r_.data(), r_.size()); \
    } while (0)
#define ARGS(...) \
    if (zend_parse_parameters(ZEND_NUM_ARGS(), __VA_ARGS__) == FAILURE) RETURN_THROWS()
#define FAIL(code)                     \
    do {                               \
        throw_basic_error({code, {}}); \
        RETURN_THROWS();               \
    } while (0)

// ---- output

RT_FUNCTION(print_string) {
    zend_long chan;
    zend_string* s;
    ARGS("lS", &chan, &s);
    GUARD_BEGIN rt::print::string(output(chan), sv(s)); GUARD_END
}
RT_FUNCTION(print_integer) {
    zend_long chan, v;
    ARGS("ll", &chan, &v);
    GUARD_BEGIN rt::print::integer(output(chan), v); GUARD_END
}
RT_FUNCTION(print_double) {
    zend_long chan;
    double v;
    ARGS("ld", &chan, &v);
    GUARD_BEGIN rt::print::number(output(chan), v); GUARD_END
}
RT_FUNCTION(print_single) {
    zend_long chan;
    double v;
    ARGS("ld", &chan, &v);
    GUARD_BEGIN rt::print::number(output(chan), v, true); GUARD_END
}
RT_FUNCTION(write_single) {
    zend_long chan;
    double v;
    ARGS("ld", &chan, &v);
    GUARD_BEGIN output(chan).write(rt::write_number(v, true)); GUARD_END
}
RT_FUNCTION(str_single) { double v; ARGS("d", &v); RETURN_STD_STRING(rt::format_single(v)); }
RT_FUNCTION(narrow_int) {
    zend_long v, bits;
    ARGS("ll", &v, &bits);
    GUARD_BEGIN RETURN_LONG(rt::narrow_int(v, static_cast<int>(bits))); GUARD_END
}
RT_FUNCTION(narrow_float) {
    double v;
    zend_long single;
    ARGS("dl", &v, &single);
    GUARD_BEGIN RETURN_DOUBLE(rt::narrow_float(v, single != 0)); GUARD_END
}
RT_FUNCTION(print_zone) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN rt::print::zone(output(chan)); GUARD_END
}
RT_FUNCTION(print_newline) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN rt::print::newline(output(chan)); GUARD_END
}
RT_FUNCTION(print_tab) {
    zend_long chan, n;
    ARGS("ll", &chan, &n);
    GUARD_BEGIN rt::print::tab(output(chan), n); GUARD_END
}
RT_FUNCTION(print_spc) {
    zend_long chan, n;
    ARGS("ll", &chan, &n);
    GUARD_BEGIN rt::print::spc(output(chan), n); GUARD_END
}
RT_FUNCTION(using_begin) {
    zend_long chan;
    zend_string* f;
    ARGS("lS", &chan, &f);
    state().using_.begin(std::string(sv(f)));
}
RT_FUNCTION(using_number) {
    zend_long chan;
    double v;
    ARGS("ld", &chan, &v);
    GUARD_BEGIN output(chan).write(state().using_.number(v)); GUARD_END
}
RT_FUNCTION(using_string) {
    zend_long chan;
    zend_string* s;
    ARGS("lS", &chan, &s);
    GUARD_BEGIN output(chan).write(state().using_.string(sv(s))); GUARD_END
}
// PRINT USING with an @ value: the next field decides, as the type of a
// variable decides in an assignment (n# = v@, s$ = v@).
RT_FUNCTION(using_value) {
    zend_long chan;
    zval* v;
    ARGS("lz", &chan, &v);
    bool string_field = state().using_.next_field_is_string();
    zval converted;
    if (!pasic::zend_host::convert_php(v, string_field ? 2 : 1, &converted)) RETURN_THROWS();
    std::string str = string_field ? std::string(sv(Z_STR(converted))) : std::string();
    double num = string_field ? 0.0 : Z_DVAL(converted);
    zval_ptr_dtor(&converted);
    GUARD_BEGIN output(chan).write(string_field ? state().using_.string(str) : state().using_.number(num)); GUARD_END
}
RT_FUNCTION(using_end) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN output(chan).write(state().using_.end()); GUARD_END
}
RT_FUNCTION(write_string) {
    zend_long chan;
    zend_string* s;
    ARGS("lS", &chan, &s);
    GUARD_BEGIN output(chan).write(rt::write_string(sv(s))); GUARD_END
}
RT_FUNCTION(write_number) {
    zend_long chan;
    double v;
    ARGS("ld", &chan, &v);
    GUARD_BEGIN output(chan).write(rt::write_number(v)); GUARD_END
}
// WRITE with an @ value: a field that INPUT # reads back as the same
// value, by the value's PHP type. Numbers in BASIC's WRITE format, true and
// false as -1 and 0, null as an empty field; arrays and objects without
// __toString are error 13.
RT_FUNCTION(write_value) {
    zend_long chan;
    zval* v;
    ARGS("lz", &chan, &v);
    ZVAL_DEREF(v);
    GUARD_BEGIN
    switch (Z_TYPE_P(v)) {
        case IS_UNDEF:
        case IS_NULL: return;
        case IS_FALSE: output(chan).write(rt::write_number(0)); return;
        case IS_TRUE: output(chan).write(rt::write_number(-1)); return;
        case IS_LONG: output(chan).write(rt::write_number(static_cast<double>(Z_LVAL_P(v)))); return;
        case IS_DOUBLE: output(chan).write(rt::write_number(Z_DVAL_P(v))); return;
        case IS_STRING: output(chan).write(rt::write_string(sv(Z_STR_P(v)))); return;
        case IS_OBJECT:
            if (Z_OBJCE_P(v)->__tostring) {
                zend_string* s = zval_try_get_string_func(v);
                if (!s) RETURN_THROWS();
                std::string text = rt::write_string(sv(s));
                zend_string_release(s);
                output(chan).write(text);
                return;
            }
            rt::raise(13, "WRITE cannot write an object");
        default:
            rt::raise(13, std::format("WRITE cannot write {}", Z_TYPE_P(v) == IS_ARRAY ? "an array" : "this value"));
    }
    GUARD_END
}
RT_FUNCTION(write_separator) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN output(chan).write(","); GUARD_END
}

// ---- input

RT_FUNCTION(input_begin) {
    zend_string* prompt;
    zend_long question;
    zend_string* fields;
    ARGS("SlS", &prompt, &question, &fields);
    GUARD_BEGIN
    for (;;) {
        rt::TextOutput& out = output(0);
        out.write(sv(prompt));
        if (question) out.write("? ");
        std::string line = keyboard_line();
        if (rt::input_line_matches(line, sv(fields))) {
            state().input.emplace(std::move(line));
            break;
        }
        // Wrong number of fields or an invalid number: ask again.
        output(0).write("Redo from start\n");
    }
    GUARD_END
}

namespace {
std::string next_input_field(zend_long chan, bool number) {
    HostState& s = state();
    if (chan == 0) {
        if (!s.input) s.input.emplace(keyboard_line());
        auto f = s.input->next_string();
        return f ? *f : std::string();
    }
    rt::OpenFile& file = s.files.get(chan);
    auto f = rt::read_input_field([&] { return file.peek(); }, [&] { return file.get(); }, number);
    if (!f) rt::raise(62);
    return *f;
}
}  // namespace

RT_FUNCTION(input_number) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN
    auto v = rt::parse_number(next_input_field(chan, true));
    RETURN_DOUBLE(v ? *v : 0.0);
    GUARD_END
}
RT_FUNCTION(input_string) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN RETURN_STD_STRING(next_input_field(chan, false)); GUARD_END
}
RT_FUNCTION(line_input) {
    zend_long chan;
    ARGS("l", &chan);
    GUARD_BEGIN
    if (chan == 0) RETURN_STD_STRING(keyboard_line());
    RETURN_STD_STRING(state().files.get(chan).line());
    GUARD_END
}

// ---- numbers

RT_FUNCTION(cint) {
    double v;
    ARGS("d", &v);
    auto r = rt::cint(v);
    if (!r) FAIL(6);
    RETURN_LONG(*r);
}
RT_FUNCTION(int) { double v; ARGS("d", &v); RETURN_DOUBLE(std::floor(v)); }
RT_FUNCTION(fix) { double v; ARGS("d", &v); RETURN_DOUBLE(std::trunc(v)); }
RT_FUNCTION(abs) {
    zval* v;
    ARGS("z", &v);
    if (Z_TYPE_P(v) == IS_LONG) RETURN_LONG(Z_LVAL_P(v) < 0 ? -Z_LVAL_P(v) : Z_LVAL_P(v));
    RETURN_DOUBLE(std::fabs(zval_get_double(v)));
}
RT_FUNCTION(sgn) { double v; ARGS("d", &v); RETURN_LONG(v > 0 ? 1 : v < 0 ? -1 : 0); }
RT_FUNCTION(sqr) {
    double v;
    ARGS("d", &v);
    if (v < 0) FAIL(5);
    RETURN_DOUBLE(std::sqrt(v));
}
RT_FUNCTION(sin) { double v; ARGS("d", &v); RETURN_DOUBLE(std::sin(v)); }
RT_FUNCTION(cos) { double v; ARGS("d", &v); RETURN_DOUBLE(std::cos(v)); }
RT_FUNCTION(tan) { double v; ARGS("d", &v); RETURN_DOUBLE(std::tan(v)); }
RT_FUNCTION(atn) { double v; ARGS("d", &v); RETURN_DOUBLE(std::atan(v)); }
RT_FUNCTION(exp) {
    double v;
    ARGS("d", &v);
    double r = std::exp(v);
    if (std::isinf(r)) FAIL(6);
    RETURN_DOUBLE(r);
}
RT_FUNCTION(log) {
    double v;
    ARGS("d", &v);
    if (v <= 0) FAIL(5);
    RETURN_DOUBLE(std::log(v));
}
RT_FUNCTION(rnd) {
    double n;
    ARGS("d", &n);
    HostState& s = state();
    if (n < 0) s.rng.seed(static_cast<std::uint32_t>(static_cast<std::int64_t>(n * 1000003)));
    if (n != 0) s.last_rnd = std::uniform_real_distribution<double>(0.0, 1.0)(s.rng);
    RETURN_DOUBLE(s.last_rnd);
}
RT_FUNCTION(randomize) {
    double n;
    ARGS("d", &n);
    state().rng.seed(static_cast<std::uint32_t>(static_cast<std::int64_t>(n * 65536)));
}
RT_FUNCTION(timer) {
    ZEND_PARSE_PARAMETERS_NONE();
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&t, &tm);
    double frac = std::chrono::duration<double>(now.time_since_epoch()).count();
    frac -= std::floor(frac);
    RETURN_DOUBLE(tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec + frac);
}

// ---- strings

RT_FUNCTION(len) {
    zend_string* s;
    ARGS("S", &s);
    RETURN_LONG(static_cast<zend_long>(ZSTR_LEN(s)));
}
RT_FUNCTION(chr) {
    zend_long c;
    ARGS("l", &c);
    if (c < 0 || c > 255) FAIL(5);
    RETURN_CHAR(static_cast<unsigned char>(c));
}
RT_FUNCTION(asc) {
    zend_string* s;
    ARGS("S", &s);
    if (ZSTR_LEN(s) == 0) FAIL(5);
    RETURN_LONG(static_cast<unsigned char>(ZSTR_VAL(s)[0]));
}
RT_FUNCTION(space) {
    zend_long n;
    ARGS("l", &n);
    if (n < 0 || n > 0x7fffffff) FAIL(5);
    RETURN_STD_STRING(std::string(static_cast<std::size_t>(n), ' '));
}
RT_FUNCTION(string_chr) {
    zend_long n, c;
    ARGS("ll", &n, &c);
    if (n < 0 || n > 0x7fffffff || c < 0 || c > 255) FAIL(5);
    RETURN_STD_STRING(std::string(static_cast<std::size_t>(n), static_cast<char>(c)));
}
RT_FUNCTION(string_str) {
    zend_long n;
    zend_string* s;
    ARGS("lS", &n, &s);
    if (n < 0 || n > 0x7fffffff || ZSTR_LEN(s) == 0) FAIL(5);
    RETURN_STD_STRING(std::string(static_cast<std::size_t>(n), ZSTR_VAL(s)[0]));
}
RT_FUNCTION(str_integer) { zend_long v; ARGS("l", &v); RETURN_STD_STRING(rt::format_integer(v)); }
RT_FUNCTION(str_double) { double v; ARGS("d", &v); RETURN_STD_STRING(rt::format_double(v)); }
RT_FUNCTION(val) { zend_string* s; ARGS("S", &s); RETURN_DOUBLE(rt::val(sv(s))); }
RT_FUNCTION(left) {
    zend_string* s;
    zend_long n;
    ARGS("Sl", &s, &n);
    if (n < 0) FAIL(5);
    RETURN_STD_STRING(std::string(sv(s).substr(0, static_cast<std::size_t>(n))));
}
RT_FUNCTION(right) {
    zend_string* s;
    zend_long n;
    ARGS("Sl", &s, &n);
    if (n < 0) FAIL(5);
    std::string_view v = sv(s);
    auto k = std::min<std::size_t>(v.size(), static_cast<std::size_t>(n));
    RETURN_STD_STRING(std::string(v.substr(v.size() - k)));
}
RT_FUNCTION(mid) {
    zend_string* s;
    zend_long start, n;
    ARGS("Sll", &s, &start, &n);
    GUARD_BEGIN RETURN_STD_STRING(rt::mid(sv(s), start, n)); GUARD_END
}
RT_FUNCTION(ltrim) { zend_string* s; ARGS("S", &s); RETURN_STD_STRING(rt::ltrim(sv(s))); }
RT_FUNCTION(rtrim) { zend_string* s; ARGS("S", &s); RETURN_STD_STRING(rt::rtrim(sv(s))); }
RT_FUNCTION(ucase) { zend_string* s; ARGS("S", &s); RETURN_STD_STRING(rt::ucase(sv(s))); }
RT_FUNCTION(lcase) { zend_string* s; ARGS("S", &s); RETURN_STD_STRING(rt::lcase(sv(s))); }
RT_FUNCTION(instr) {
    zend_long start;
    zend_string *s, *f;
    ARGS("lSS", &start, &s, &f);
    GUARD_BEGIN RETURN_LONG(rt::instr(start, sv(s), sv(f))); GUARD_END
}
RT_FUNCTION(hex) { zend_long v; ARGS("l", &v); RETURN_STD_STRING(rt::hex(v)); }
RT_FUNCTION(oct) { zend_long v; ARGS("l", &v); RETURN_STD_STRING(rt::oct(v)); }
RT_FUNCTION(mid_assign) {
    zend_string *s, *repl;
    zend_long start, length;
    ARGS("SllS", &s, &start, &length, &repl);
    GUARD_BEGIN RETURN_STD_STRING(rt::mid_assign(std::string(sv(s)), start, length, sv(repl))); GUARD_END
}
RT_FUNCTION(fixstr) {
    zend_string* s;
    zend_long n;
    ARGS("Sl", &s, &n);
    if (static_cast<zend_long>(ZSTR_LEN(s)) == n) RETURN_STR_COPY(s);
    RETURN_STD_STRING(rt::fixstr(sv(s), n));
}
RT_FUNCTION(mkd) { double v; ARGS("d", &v); RETURN_STD_STRING(rt::mkd(v)); }
RT_FUNCTION(mks) { double v; ARGS("d", &v); RETURN_STD_STRING(rt::mks(v)); }
RT_FUNCTION(mki) { zend_long v; ARGS("l", &v); GUARD_BEGIN RETURN_STD_STRING(rt::mki(v)); GUARD_END }
RT_FUNCTION(mkl) { zend_long v; ARGS("l", &v); GUARD_BEGIN RETURN_STD_STRING(rt::mkl(v)); GUARD_END }
RT_FUNCTION(cvd) { zend_string* s; ARGS("S", &s); GUARD_BEGIN RETURN_DOUBLE(rt::cvd(sv(s))); GUARD_END }
RT_FUNCTION(cvs) { zend_string* s; ARGS("S", &s); GUARD_BEGIN RETURN_DOUBLE(rt::cvs(sv(s))); GUARD_END }
RT_FUNCTION(varptr_string) { zend_string* s; ARGS("S", &s); RETURN_STD_STRING(rt::varptr_string(sv(s))); }
RT_FUNCTION(varptr_number) { double v; ARGS("d", &v); RETURN_STD_STRING(rt::varptr_number(v)); }
RT_FUNCTION(mksmbf) { double v; ARGS("d", &v); GUARD_BEGIN RETURN_STD_STRING(rt::mksmbf(v)); GUARD_END }
RT_FUNCTION(cvsmbf) { zend_string* s; ARGS("S", &s); GUARD_BEGIN RETURN_DOUBLE(rt::cvsmbf(sv(s))); GUARD_END }
RT_FUNCTION(mkdmbf) { double v; ARGS("d", &v); GUARD_BEGIN RETURN_STD_STRING(rt::mkdmbf(v)); GUARD_END }
RT_FUNCTION(cvdmbf) { zend_string* s; ARGS("S", &s); GUARD_BEGIN RETURN_DOUBLE(rt::cvdmbf(sv(s))); GUARD_END }
RT_FUNCTION(cvi) { zend_string* s; ARGS("S", &s); GUARD_BEGIN RETURN_LONG(rt::cvi(sv(s))); GUARD_END }
RT_FUNCTION(cvl) { zend_string* s; ARGS("S", &s); GUARD_BEGIN RETURN_LONG(rt::cvl(sv(s))); GUARD_END }

namespace {
std::string local_time(const char* format) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, format, &tm);
    return buf;
}
}  // namespace

RT_FUNCTION(date) { ZEND_PARSE_PARAMETERS_NONE(); RETURN_STD_STRING(local_time("%m-%d-%Y")); }
RT_FUNCTION(time) { ZEND_PARSE_PARAMETERS_NONE(); RETURN_STD_STRING(local_time("%H:%M:%S")); }

// ---- arrays and records
// An array is a PHP array: key 0 holds the bounds [lower1, upper1, ...],
// keys 1.. the elements in row-major order.

RT_FUNCTION(dim) {
    zval* args;
    int argc;
    ZEND_PARSE_PARAMETERS_START(1, -1)
        Z_PARAM_VARIADIC('+', args, argc)
    ZEND_PARSE_PARAMETERS_END();
    constexpr zend_long kMax = 16 * 1024 * 1024;
    // Without bounds: an erased dynamic array, which no subscript fits.
    zend_long count = argc == 1 ? 0 : 1;
    zval bounds;
    array_init_size(&bounds, static_cast<uint32_t>(argc - 1));
    for (int i = 1; i + 1 < argc; i += 2) {
        zend_long lo = zval_get_long(&args[i]);
        zend_long hi = zval_get_long(&args[i + 1]);
        if (hi < lo || hi - lo + 1 > kMax || (count *= hi - lo + 1) > kMax) {
            zval_ptr_dtor(&bounds);
            FAIL(hi < lo ? 9 : 7);
        }
        add_next_index_long(&bounds, lo);
        add_next_index_long(&bounds, hi);
    }
    array_init_size(return_value, static_cast<uint32_t>(count + 1));
    add_next_index_zval(return_value, &bounds);
    // Records are objects: every element gets one of its own.
    bool records = pasic::zend_host::is_record(&args[0]);
    for (zend_long i = 0; i < count; ++i) {
        if (records) {
            zval elem;
            pasic::zend_host::new_record_like(&elem, &args[0]);
            add_next_index_zval(return_value, &elem);
            continue;
        }
        Z_TRY_ADDREF(args[0]);
        add_next_index_zval(return_value, &args[0]);
    }
}

namespace {
// Bounds of a PASIC array: [lower1, upper1, lower2, upper2, ...].
std::vector<zend_long> array_bounds(zval* arr) {
    std::vector<zend_long> out;
    arr = deref(arr);
    zval* b = Z_TYPE_P(arr) == IS_ARRAY ? zend_hash_index_find(Z_ARRVAL_P(arr), 0) : nullptr;
    if (!b || Z_TYPE_P(b) != IS_ARRAY) return out;
    zval* v;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(b), v) { out.push_back(zval_get_long(v)); }
    ZEND_HASH_FOREACH_END();
    return out;
}
}  // namespace

// REDIM PRESERVE: copies the elements of `old` whose subscripts exist in `fresh`.
RT_FUNCTION(array_preserve) {
    zval *old, *fresh;
    ARGS("zz", &old, &fresh);
    old = deref(old);
    std::vector<zend_long> ob = array_bounds(old), nb = array_bounds(fresh);
    RETVAL_COPY(fresh);
    if (ob.size() != nb.size() || ob.empty()) return;
    std::size_t dims = nb.size() / 2;
    std::vector<zend_long> sub(dims);
    for (std::size_t d = 0; d < dims; ++d) sub[d] = nb[2 * d];
    SEPARATE_ARRAY(return_value);
    for (zend_long key = 1;; ++key) {
        bool inside = true;
        zend_long offset = 0;
        for (std::size_t d = 0; d < dims; ++d) {
            if (sub[d] < ob[2 * d] || sub[d] > ob[2 * d + 1]) inside = false;
            offset = offset * (ob[2 * d + 1] - ob[2 * d] + 1) + (sub[d] - ob[2 * d]);
        }
        if (inside) {
            if (zval* v = zend_hash_index_find(Z_ARRVAL_P(old), offset + 1)) {
                Z_TRY_ADDREF_P(v);
                zend_hash_index_update(Z_ARRVAL_P(return_value), key, v);
            }
        }
        // Next subscript, row-major (last dimension fastest).
        std::size_t d = dims;
        while (d > 0) {
            --d;
            if (++sub[d] <= nb[2 * d + 1]) break;
            sub[d] = nb[2 * d];
            if (d == 0) return;
        }
    }
}

// ERASE of a static array: same bounds, every element the default.
RT_FUNCTION(array_reset) {
    zval *arr, *def;
    ARGS("zz", &arr, &def);
    arr = deref(arr);
    if (Z_TYPE_P(arr) != IS_ARRAY) FAIL(9);
    zval* bounds = zend_hash_index_find(Z_ARRVAL_P(arr), 0);
    if (!bounds) FAIL(9);
    uint32_t count = zend_hash_num_elements(Z_ARRVAL_P(arr)) - 1;
    array_init_size(return_value, count + 1);
    Z_TRY_ADDREF_P(bounds);
    add_next_index_zval(return_value, bounds);
    bool records = pasic::zend_host::is_record(def);
    for (uint32_t i = 0; i < count; ++i) {
        if (records) {
            zval elem;
            pasic::zend_host::new_record_like(&elem, def);
            add_next_index_zval(return_value, &elem);
            continue;
        }
        Z_TRY_ADDREF_P(def);
        add_next_index_zval(return_value, def);
    }
}

RT_FUNCTION(index) {
    zval* args;
    int argc;
    ZEND_PARSE_PARAMETERS_START(2, -1)
        Z_PARAM_VARIADIC('+', args, argc)
    ZEND_PARSE_PARAMETERS_END();
    zval* arr = deref(&args[0]);
    zval* bounds = Z_TYPE_P(arr) == IS_ARRAY ? zend_hash_index_find(Z_ARRVAL_P(arr), 0) : nullptr;
    if (!bounds || Z_TYPE_P(bounds) != IS_ARRAY ||
        zend_hash_num_elements(Z_ARRVAL_P(bounds)) != static_cast<uint32_t>(2 * (argc - 1))) {
        FAIL(9);
    }
    zend_long offset = 0;
    for (int i = 1; i < argc; ++i) {
        zend_long lo = Z_LVAL_P(zend_hash_index_find(Z_ARRVAL_P(bounds), 2 * (i - 1)));
        zend_long hi = Z_LVAL_P(zend_hash_index_find(Z_ARRVAL_P(bounds), 2 * (i - 1) + 1));
        zend_long v = zval_get_long(&args[i]);
        if (v < lo || v > hi) FAIL(9);
        offset = offset * (hi - lo + 1) + (v - lo);
    }
    RETURN_LONG(offset + 1);
}

namespace {
void bound(INTERNAL_FUNCTION_PARAMETERS, bool upper) {
    zval* arr;
    zend_long dim;
    ARGS("zl", &arr, &dim);
    arr = deref(arr);
    zval* bounds = Z_TYPE_P(arr) == IS_ARRAY ? zend_hash_index_find(Z_ARRVAL_P(arr), 0) : nullptr;
    zval* b = bounds && Z_TYPE_P(bounds) == IS_ARRAY && dim >= 1
                  ? zend_hash_index_find(Z_ARRVAL_P(bounds), 2 * (dim - 1) + (upper ? 1 : 0))
                  : nullptr;
    if (!b) FAIL(9);
    RETURN_LONG(Z_LVAL_P(b));
}
}  // namespace

RT_FUNCTION(array_count) {
    zval* arr;
    zend_long keys;
    ARGS("zl", &arr, &keys);
    arr = deref(arr);
    zval* bounds = Z_TYPE_P(arr) == IS_ARRAY ? zend_hash_index_find(Z_ARRVAL_P(arr), 0) : nullptr;
    if (!bounds || Z_TYPE_P(bounds) != IS_ARRAY) FAIL(9);
    uint32_t dims = zend_hash_num_elements(Z_ARRVAL_P(bounds)) / 2;
    if (keys > 0 && dims != 0 && static_cast<uint32_t>(keys) != dims) {
        throw_basic_error({9, std::format("FOREACH has {} key variable{} for an array with {} dimension{}", keys,
                                          keys == 1 ? "" : "s", dims, dims == 1 ? "" : "s")});
        RETURN_THROWS();
    }
    RETURN_LONG(static_cast<zend_long>(zend_hash_num_elements(Z_ARRVAL_P(arr))) - 1);
}

RT_FUNCTION(array_subscript) {
    zval* arr;
    zend_long key, dim;
    ARGS("zll", &arr, &key, &dim);
    arr = deref(arr);
    zval* bounds = Z_TYPE_P(arr) == IS_ARRAY ? zend_hash_index_find(Z_ARRVAL_P(arr), 0) : nullptr;
    if (!bounds || Z_TYPE_P(bounds) != IS_ARRAY) FAIL(9);
    auto dims = static_cast<zend_long>(zend_hash_num_elements(Z_ARRVAL_P(bounds)) / 2);
    if (dim < 1 || dim > dims) FAIL(9);
    zend_long rest = key - 1;  // row-major offset
    zend_long sub = 0;
    for (zend_long d = dims; d >= dim; --d) {
        zend_long lo = Z_LVAL_P(zend_hash_index_find(Z_ARRVAL_P(bounds), 2 * (d - 1)));
        zend_long hi = Z_LVAL_P(zend_hash_index_find(Z_ARRVAL_P(bounds), 2 * (d - 1) + 1));
        zend_long n = hi - lo + 1;
        sub = lo + rest % n;
        rest /= n;
    }
    RETURN_LONG(sub);
}

RT_FUNCTION(lbound) { bound(INTERNAL_FUNCTION_PARAM_PASSTHRU, false); }
RT_FUNCTION(ubound) { bound(INTERNAL_FUNCTION_PARAM_PASSTHRU, true); }

// ---- DATA

RT_FUNCTION(read_number) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN RETURN_DOUBLE(state().data.read_number()); GUARD_END
}
RT_FUNCTION(read_string) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN RETURN_STD_STRING(state().data.read_string()); GUARD_END
}
RT_FUNCTION(restore) {
    zend_long i;
    ARGS("l", &i);
    state().data.restore(i);
}

// ---- files

RT_FUNCTION(open) {
    zend_string* path;
    zend_long mode, number, reclen, access, lock;
    ARGS("Slllll", &path, &mode, &number, &reclen, &access, &lock);
    GUARD_BEGIN
    state().files.open(std::string(sv(path)), static_cast<rt::FileMode>(mode), number, reclen,
                       static_cast<rt::FileAccess>(access), static_cast<rt::FileLock>(lock));
    GUARD_END
}
RT_FUNCTION(close) {
    zend_long number;
    ARGS("l", &number);
    GUARD_BEGIN
    release_fields(number);
    state().files.close(number);
    GUARD_END
}
RT_FUNCTION(field) {
    zend_long number, offset, width;
    zval* var;
    ARGS("lllz", &number, &offset, &width, &var);
    GUARD_BEGIN
    rt::OpenFile& file = state().files.get(number);
    if (file.mode() != rt::FileMode::Random) rt::raise(54);
    if (offset < 0 || width < 0 || offset + width > file.record_length()) rt::raise(50, "FIELD overflow");
    if (!Z_ISREF_P(var)) rt::raise(51);
    zend_reference* ref = Z_REF_P(var);
    auto& list = state().fields[number];
    bool found = false;
    for (auto& b : list) {
        if (b.ref == ref) {
            b.offset = offset;
            b.width = width;
            found = true;
        }
    }
    if (!found) {
        GC_ADDREF(ref);
        list.push_back(FieldBinding{ref, offset, width});
    }
    set_string(var, std::string_view(file.buffer()).substr(static_cast<std::size_t>(offset), static_cast<std::size_t>(width)));
    GUARD_END
}
RT_FUNCTION(get) {
    zend_long number, record;
    ARGS("ll", &number, &record);
    GUARD_BEGIN
    state().files.get(number).get_record(record);
    refresh_fields(number);
    GUARD_END
}
RT_FUNCTION(put) {
    zend_long number, record;
    ARGS("ll", &number, &record);
    GUARD_BEGIN state().files.get(number).put_record(record); GUARD_END
}
RT_FUNCTION(get_bytes) {
    zend_long number, pos, count;
    ARGS("lll", &number, &pos, &count);
    GUARD_BEGIN
    rt::OpenFile& f = state().files.get(number);
    std::string bytes = f.get_bytes(pos, count);
    if (f.mode() == rt::FileMode::Random) refresh_fields(number);  // the record buffer changed
    RETURN_STD_STRING(bytes);
    GUARD_END
}
RT_FUNCTION(put_bytes) {
    zend_long number, pos;
    zend_string* bytes;
    ARGS("llS", &number, &pos, &bytes);
    GUARD_BEGIN
    rt::OpenFile& f = state().files.get(number);
    f.put_bytes(pos, sv(bytes));
    if (f.mode() == rt::FileMode::Random) refresh_fields(number);
    GUARD_END
}
RT_FUNCTION(seek) {
    zend_long number, pos;
    ARGS("ll", &number, &pos);
    GUARD_BEGIN state().files.get(number).seek(pos); GUARD_END
}
RT_FUNCTION(seek_position) {
    zend_long number;
    ARGS("l", &number);
    GUARD_BEGIN RETURN_LONG(state().files.get(number).position()); GUARD_END
}
RT_FUNCTION(loc) {
    zend_long number;
    ARGS("l", &number);
    GUARD_BEGIN RETURN_LONG(state().files.get(number).loc()); GUARD_END
}
// INPUT$(n[, #file]); from the keyboard (console only) without echo.
RT_FUNCTION(input_chars) {
    zend_long count, number;
    ARGS("ll", &count, &number);
    GUARD_BEGIN
    if (count < 1 || count > 32767) rt::raise(5);
    if (number != 0) RETURN_STD_STRING(state().files.get(number).read_chars(count));
    console();
    std::string out;
    while (static_cast<zend_long>(out.size()) < count) {
        std::string key = wait_key();
        if (key.empty()) rt::raise(62);
        out += key;
    }
    out.resize(static_cast<std::size_t>(count));
    RETURN_STD_STRING(out);
    GUARD_END
}

namespace {
void set_field(INTERNAL_FUNCTION_PARAMETERS, bool right) {
    zval* var;
    zend_string* value;
    ARGS("zS", &var, &value);
    GUARD_BEGIN
    auto place = [&](std::string_view v, std::size_t width) {
        std::string s(v.substr(0, width));
        if (right) return std::string(width - s.size(), ' ') + s;
        s.resize(width, ' ');
        return s;
    };
    if (Z_ISREF_P(var)) {
        for (auto& [number, list] : state().fields) {
            for (const auto& b : list) {
                if (b.ref != Z_REF_P(var)) continue;
                std::string& buf = state().files.get(number).buffer();
                buf.replace(static_cast<std::size_t>(b.offset), static_cast<std::size_t>(b.width),
                            place(sv(value), static_cast<std::size_t>(b.width)));
                refresh_fields(number);
                return;
            }
        }
    }
    zval* target = deref(var);
    std::size_t width = Z_TYPE_P(target) == IS_STRING ? Z_STRLEN_P(target) : 0;
    set_string(var, place(sv(value), width));
    GUARD_END
}
}  // namespace

RT_FUNCTION(lset) { set_field(INTERNAL_FUNCTION_PARAM_PASSTHRU, false); }
RT_FUNCTION(rset) { set_field(INTERNAL_FUNCTION_PARAM_PASSTHRU, true); }

RT_FUNCTION(eof) {
    zend_long number;
    ARGS("l", &number);
    GUARD_BEGIN RETURN_LONG(state().files.get(number).eof() ? -1 : 0); GUARD_END
}
RT_FUNCTION(lof) {
    zend_long number;
    ARGS("l", &number);
    GUARD_BEGIN RETURN_LONG(state().files.get(number).lof()); GUARD_END
}
RT_FUNCTION(freefile) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN RETURN_LONG(state().files.free_file()); GUARD_END
}
RT_FUNCTION(kill) {
    zend_string* path;
    ARGS("S", &path);
    GUARD_BEGIN
    php_stream_wrapper* w = php_stream_locate_url_wrapper(ZSTR_VAL(path), nullptr, 0);
    if (!w || !w->wops->unlink || !w->wops->unlink(w, ZSTR_VAL(path), 0, nullptr)) rt::raise(53, std::string(sv(path)));
    GUARD_END
}

// ---- DOS file system statements, through PHP's functions (so stream
// wrappers and open_basedir apply)

namespace {
// Calls the PHP function `name` with its warnings silenced (they become
// BASIC errors). False if it threw, failed or returned false.
bool php_quiet(const char* name, std::initializer_list<std::string_view> args, zval* result = nullptr) {
    zval fn, ret;
    ZVAL_STRING(&fn, name);
    std::vector<zval> params;
    for (auto a : args) {
        zval z;
        ZVAL_STRINGL(&z, a.data(), a.size());
        params.push_back(z);
    }
    int saved = EG(error_reporting);
    EG(error_reporting) = 0;
    zend_result r = call_user_function(nullptr, nullptr, &fn, &ret, static_cast<std::uint32_t>(params.size()), params.data());
    EG(error_reporting) = saved;
    zval_ptr_dtor(&fn);
    for (auto& p : params) zval_ptr_dtor(&p);
    bool ok = r == SUCCESS && !EG(exception) && Z_TYPE(ret) != IS_FALSE;
    if (result && ok) {
        ZVAL_COPY_VALUE(result, &ret);
    } else {
        zval_ptr_dtor(&ret);
    }
    return ok;
}
}  // namespace

RT_FUNCTION(name) {
    zend_string *from, *to;
    ARGS("SS", &from, &to);
    GUARD_BEGIN
    if (!php_quiet("file_exists", {sv(from)})) rt::raise(53, std::string(sv(from)));
    if (php_quiet("file_exists", {sv(to)})) rt::raise(58, std::string(sv(to)));
    if (!php_quiet("rename", {sv(from), sv(to)})) rt::raise(75, std::string(sv(from)));
    GUARD_END
}
RT_FUNCTION(mkdir) {
    zend_string* path;
    ARGS("S", &path);
    GUARD_BEGIN if (!php_quiet("mkdir", {sv(path)})) rt::raise(75, std::string(sv(path))); GUARD_END
}
RT_FUNCTION(rmdir) {
    zend_string* path;
    ARGS("S", &path);
    GUARD_BEGIN if (!php_quiet("rmdir", {sv(path)})) rt::raise(75, std::string(sv(path))); GUARD_END
}
RT_FUNCTION(chdir) {
    zend_string* path;
    ARGS("S", &path);
    GUARD_BEGIN if (!php_quiet("chdir", {sv(path)})) rt::raise(76, std::string(sv(path))); GUARD_END
}
RT_FUNCTION(files) {
    zend_string* spec_arg;
    ARGS("S", &spec_arg);
    GUARD_BEGIN
    rt::FilesSpec spec = rt::files_spec(sv(spec_arg));
    zval names;
    if (!php_quiet("scandir", {spec.directory}, &names) || Z_TYPE(names) != IS_ARRAY) rt::raise(76, spec.directory);
    std::vector<rt::DirEntry> entries;
    zval* entry;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL(names), entry) {
        if (Z_TYPE_P(entry) != IS_STRING) continue;
        std::string name(Z_STRVAL_P(entry), Z_STRLEN_P(entry));
        bool dir = php_quiet("is_dir", {spec.directory + "/" + name});
        entries.push_back({std::move(name), dir});
    }
    ZEND_HASH_FOREACH_END();
    zval_ptr_dtor(&names);
    std::string directory = spec.directory;
    zval cwd;
    if (directory == "." && php_quiet("getcwd", {}, &cwd)) {
        if (Z_TYPE(cwd) == IS_STRING) directory.assign(Z_STRVAL(cwd), Z_STRLEN(cwd));
        zval_ptr_dtor(&cwd);
    }
    rt::print::string(output(0), rt::files_listing(directory, std::move(entries), spec.pattern));
    GUARD_END
}
RT_FUNCTION(lock) {
    zend_long number, on;
    ARGS("ll", &number, &on);
    GUARD_BEGIN
    rt::OpenFile& f = state().files.get(number);
    if (on) {
        f.lock(true);
    } else {
        f.unlock();
    }
    GUARD_END
}
RT_FUNCTION(file_width) {
    zend_long number, width;
    ARGS("ll", &number, &width);
    GUARD_BEGIN state().files.get(number).set_width(width); GUARD_END
}
RT_FUNCTION(fileattr) {
    zend_long number, attribute;
    ARGS("ll", &number, &attribute);
    GUARD_BEGIN
    rt::OpenFile& f = state().files.get(number);
    if (attribute == 1) RETURN_LONG(f.mode_code());
    if (attribute == 2) RETURN_LONG(f.handle());
    rt::raise(5);
    GUARD_END
}

// ---- environment

RT_FUNCTION(environ) {
    zend_string* assignment;
    ARGS("S", &assignment);
    GUARD_BEGIN
    std::string_view a = sv(assignment);
    std::size_t eq = a.find('=');
    if (eq == std::string_view::npos || eq == 0) rt::raise(5, std::string(a));
    // QuickBASIC: an empty value removes the variable (PHP: putenv("NAME")).
    std::string_view setting = eq + 1 == a.size() ? a.substr(0, eq) : a;
    if (!php_quiet("putenv", {setting})) rt::raise(5, std::string(a));
    GUARD_END
}
RT_FUNCTION(sleep) {
    double seconds;
    ARGS("d", &seconds);
    HostState& s = state();
    if (s.console) {
        // On the console a key ends the wait (and stays to be read).
        s.console->flush();
        auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (s.keys.empty()) {
            int wait_ms = 100;
            if (seconds > 0) {
                auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now());
                if (left.count() <= 0) break;
                wait_ms = static_cast<int>(std::min<std::int64_t>(left.count(), 100));
            }
            if (!poll_keys(wait_ms) && s.keys.empty()) break;  // end of input
        }
        return;
    }
    if (seconds <= 0) return;  // waiting for a key needs the console
    php_output_flush_all();
    usleep(static_cast<useconds_t>(std::min(seconds, 1e6) * 1e6));
}
RT_FUNCTION(fre) {
    zend_long which;
    ARGS("l", &which);
    (void)which;
    std::int64_t limit = PG(memory_limit);
    std::int64_t used = static_cast<std::int64_t>(zend_memory_usage(0));
    std::int64_t free = limit <= 0 ? 2147483647 : std::max<std::int64_t>(0, limit - used);
    RETURN_LONG(std::min<std::int64_t>(free, 2147483647));
}
RT_FUNCTION(trace) {
    zend_long on;
    ARGS("l", &on);
    state().trace = on != 0;
}
RT_FUNCTION(trace_line) {
    zend_long line;
    ARGS("l", &line);
    if (!state().trace) return;
    GUARD_BEGIN rt::print::string(output(0), "[" + std::to_string(line) + "]"); GUARD_END
}

// ---- errors and program control

RT_FUNCTION(program_init) {
    zend_string *handler, *data;
    ARGS("SS", &handler, &data);
    HostState& s = state();
    s.handler = std::string(sv(handler));
    s.handler_entry = 0;
    s.in_handler = false;
    s.err = s.erl = 0;
    s.data.load(sv(data));
}
RT_FUNCTION(on_error_goto) {
    zend_long entry;
    ARGS("l", &entry);
    HostState& s = state();
    s.handler_entry = entry;
    // Inside a handler, ON ERROR GOTO 0 re-raises the current error.
    if (entry == 0 && s.in_handler && s.err) FAIL(static_cast<int>(s.err));
}
RT_FUNCTION(raise) {
    zend_long code;
    zend_string* detail = nullptr;
    ARGS("l|S", &code, &detail);
    if (code < 1 || code > 255) code = 5;
    throw_basic_error({static_cast<int>(code), detail ? std::string(sv(detail)) : std::string()});
    RETURN_THROWS();
}
RT_FUNCTION(err) { ZEND_PARSE_PARAMETERS_NONE(); RETURN_LONG(state().err); }
RT_FUNCTION(erl) { ZEND_PARSE_PARAMETERS_NONE(); RETURN_LONG(state().erl); }
RT_FUNCTION(err_description) { ZEND_PARSE_PARAMETERS_NONE(); RETURN_STD_STRING(state().err_description); }
RT_FUNCTION(end_program) {
    ZEND_PARSE_PARAMETERS_NONE();
    zend_throw_unwind_exit();
}

// Called from the catch block of a function that traps errors. Runs the
// active ON ERROR handler and returns its resume mode (0 RESUME, 1 RESUME
// NEXT, 2+k RESUME label k), or -1 to rethrow the exception.
namespace {
// ERR, ERL, and ERR$ for a caught exception.
void record_error(zend_object* obj) {
    HostState& s = state();
    zend_long code = 255;
    zend_class_entry* base = instanceof_function(obj->ce, zend_ce_exception) ? zend_ce_exception : zend_ce_error;
    if (instanceof_function(obj->ce, pasic_error_ce)) {
        zval rv;
        code = zval_get_long(zend_read_property_ex(base, obj, ZSTR_KNOWN(ZEND_STR_CODE), 1, &rv));
    } else if (instanceof_function(obj->ce, zend_ce_division_by_zero_error)) {
        code = 11;
    } else if (instanceof_function(obj->ce, zend_ce_type_error) && !instanceof_function(obj->ce, zend_ce_argument_count_error)) {
        code = 13;  // a PHP function rejected an argument
    } else if (instanceof_function(obj->ce, zend_ce_argument_count_error) || instanceof_function(obj->ce, zend_ce_value_error)) {
        code = 5;   // Illegal function call
    } else if (instanceof_function(obj->ce, zend_ce_arithmetic_error)) {
        code = 6;
    }
    zval rv1, rv2;
    zval* line = zend_read_property_ex(base, obj, ZSTR_KNOWN(ZEND_STR_LINE), 1, &rv1);
    zval* message = zend_read_property_ex(base, obj, ZSTR_KNOWN(ZEND_STR_MESSAGE), 1, &rv2);
    s.err = code;
    s.erl = zval_get_long(line);
    s.err_description = Z_TYPE_P(message) == IS_STRING ? std::string(Z_STRVAL_P(message), Z_STRLEN_P(message)) : "";
}
}  // namespace

RT_FUNCTION(error_catch) {
    zval* exc;
    ARGS("z", &exc);
    if (Z_TYPE_P(exc) == IS_OBJECT) record_error(Z_OBJ_P(exc));
}
RT_FUNCTION(error_clear) {
    ZEND_PARSE_PARAMETERS_NONE();
    state().err = 0;
}
RT_FUNCTION(error_trap) {
    zval* exc;
    ARGS("z", &exc);
    HostState& s = state();
    if (s.handler_entry == 0 || s.in_handler || Z_TYPE_P(exc) != IS_OBJECT) RETURN_LONG(-1);
    record_error(Z_OBJ_P(exc));
    if (s.handler_entry == -1) RETURN_LONG(1);  // ON ERROR RESUME NEXT: ERR stays set
    if (s.handler.empty()) RETURN_LONG(-1);

    auto* fn = static_cast<zend_function*>(zend_hash_str_find_ptr(EG(function_table), s.handler.data(), s.handler.size()));
    if (!fn) RETURN_LONG(-1);
    zval arg, result;
    ZVAL_LONG(&arg, s.handler_entry);
    ZVAL_UNDEF(&result);
    zend_fcall_info fci{};
    fci.size = sizeof fci;
    fci.retval = &result;
    fci.params = &arg;
    fci.param_count = 1;
    ZVAL_UNDEF(&fci.function_name);
    zend_fcall_info_cache fcc{};
    fcc.function_handler = fn;
    s.in_handler = true;
    zend_call_function(&fci, &fcc);
    s.in_handler = false;
    if (EG(exception)) {
        // An error inside the handler ends the program.
        s.handler_entry = 0;
        zval_ptr_dtor(&result);
        RETURN_THROWS();
    }
    s.err = 0;
    zend_long mode = zval_get_long(&result);
    zval_ptr_dtor(&result);
    RETURN_LONG(mode);
}

// ---- screen: graphics modes (designs/GRAPHICS.md) or the console

namespace {
void require_console() {
    if (!console_capability()) rt::raise(73, "text mode needs the console capability (PHP CLI only)");
}
}  // namespace

RT_FUNCTION(cls) {
    zend_long m;
    ARGS("l", &m);
    GUARD_BEGIN
    if (pasic::zend_host::graphics_active()) {
        pasic::zend_host::graphics().cls();
    } else {
        require_console();
        console().cls(m);
    }
    GUARD_END
}
RT_FUNCTION(color) {
    zend_long fg, bg;
    ARGS("ll", &fg, &bg);
    GUARD_BEGIN
    if (pasic::zend_host::graphics_active()) {
        pasic::zend_host::graphics().color(fg, bg);
    } else {
        require_console();
        console().color(fg, bg);
    }
    GUARD_END
}
// SCREEN 0 leaves graphics; other modes need the graphics capability.
RT_FUNCTION(screen) {
    zend_long mode, colorswitch, apage, vpage;
    ARGS("llll", &mode, &colorswitch, &apage, &vpage);
    GUARD_BEGIN
    namespace zh = pasic::zend_host;
    if (mode == 0 || (mode == -1 && !zh::graphics_active())) {
        if (zh::graphics_active()) {
            zh::graphics().screen(0, -1, -1, -1);
        } else if (console_capability()) {
            console().screen(mode < 0 ? 0 : mode);
        }
    } else if (zh::graphics_capability()) {
        zh::graphics().screen(mode, colorswitch, apage, vpage);
    } else {
        require_console();
        console().screen(mode);
    }
    GUARD_END
}

// ---- console (registered in the CLI only)

RT_FUNCTION(locate) {
    zend_long row, col, cursor;
    ARGS("lll", &row, &col, &cursor);
    GUARD_BEGIN console().locate(row, col, cursor); GUARD_END
}
RT_FUNCTION(width) {
    zend_long cols, rows;
    ARGS("ll", &cols, &rows);
    GUARD_BEGIN console().width(cols, rows); GUARD_END
}
RT_FUNCTION(view_print) {
    zend_long top, bottom;
    ARGS("ll", &top, &bottom);
    GUARD_BEGIN console().view_print(top, bottom); GUARD_END
}
RT_FUNCTION(beep) {
    ZEND_PARSE_PARAMETERS_NONE();
    GUARD_BEGIN
    rt::Speaker& sp = speaker();
    if (state().audible) {
        sp.beep();
    } else {
        console().beep();
    }
    GUARD_END
}
RT_FUNCTION(play) {
    zend_string* music;
    ARGS("S", &music);
    GUARD_BEGIN speaker().play(std::string_view(ZSTR_VAL(music), ZSTR_LEN(music))); GUARD_END
}
RT_FUNCTION(sound) {
    double frequency, ticks;
    ARGS("dd", &frequency, &ticks);
    GUARD_BEGIN speaker().sound(frequency, ticks); GUARD_END
}
RT_FUNCTION(play_count) {
    zend_long n;
    ARGS("l", &n);
    GUARD_BEGIN RETURN_LONG(speaker().queued_notes()); GUARD_END
}
RT_FUNCTION(inkey) {
    ZEND_PARSE_PARAMETERS_NONE();
    std::string k = inkey();
    if (EG(exception)) RETURN_THROWS();
    RETURN_STD_STRING(k);
}
RT_FUNCTION(printer_width) {
    zend_long width;
    ARGS("l", &width);
    if (width < 1 || width > 255) FAIL(5);
    state().printer.set_width(width == 255 ? 0 : static_cast<std::size_t>(width));
}
RT_FUNCTION(lpos) {
    zend_long n;
    ARGS("l", &n);
    (void)n;  // LPT1 only
    RETURN_LONG(static_cast<zend_long>(state().printer.column() + 1));
}
RT_FUNCTION(screen_at) {
    zend_long row, col, attribute;
    ARGS("lll", &row, &col, &attribute);
    GUARD_BEGIN RETURN_LONG(console().screen_at(row, col, attribute != 0)); GUARD_END
}
RT_FUNCTION(csrlin) {
    ZEND_PARSE_PARAMETERS_NONE();
    RETURN_LONG(state().console ? state().console->csrlin() : 1);
}
RT_FUNCTION(pos) {
    ZEND_PARSE_PARAMETERS_NONE();
    HostState& s = state();
    RETURN_LONG(s.console ? s.console->pos() : static_cast<zend_long>(s.screen.column() + 1));
}
RT_FUNCTION(peek) { zend_long a; ARGS("l", &a); GUARD_BEGIN RETURN_LONG(dos().peek(a)); GUARD_END }
RT_FUNCTION(poke) {
    zend_long a, v;
    ARGS("ll", &a, &v);
    GUARD_BEGIN dos().poke(a, v); GUARD_END
}
RT_FUNCTION(def_seg) { zend_long seg; ARGS("l", &seg); GUARD_BEGIN dos().def_seg(seg); GUARD_END }
RT_FUNCTION(varseg) {
    zend_string* name;
    zend_long key;
    ARGS("Sl", &name, &key);
    GUARD_BEGIN RETURN_LONG(dos().varseg(std::string(sv(name)))); GUARD_END
}
RT_FUNCTION(varptr) {
    zend_string* name;
    zend_long key, size;
    ARGS("Sll", &name, &key, &size);
    RETURN_LONG(rt::DosMemory::varptr(key, size));
}
RT_FUNCTION(call_absolute) {
    zend_long offset;
    ARGS("l", &offset);
    GUARD_BEGIN dos().call_absolute(offset, state().console.get()); GUARD_END
}

PHP_FUNCTION(pasic_version) {
    ZEND_PARSE_PARAMETERS_NONE();
    RETURN_STRING(PHP_PASIC_VERSION);
}

#define RT_ENTRY(name) ZEND_NS_FALIAS("PASIC\\Runtime", name, pasic_rt_##name, arginfo_pasic_any)

static const zend_function_entry pasic_functions[] = {
    RT_ENTRY(print_string) RT_ENTRY(print_integer) RT_ENTRY(print_double) RT_ENTRY(print_zone)
    RT_ENTRY(print_single) RT_ENTRY(write_single) RT_ENTRY(str_single) RT_ENTRY(narrow_int) RT_ENTRY(narrow_float)
    RT_ENTRY(print_newline) RT_ENTRY(print_tab) RT_ENTRY(print_spc) RT_ENTRY(using_begin)
    RT_ENTRY(using_number) RT_ENTRY(using_string) RT_ENTRY(using_end) RT_ENTRY(write_string)
    RT_ENTRY(write_number) RT_ENTRY(write_value) RT_ENTRY(using_value) RT_ENTRY(write_separator)
    RT_ENTRY(input_begin) RT_ENTRY(input_number) RT_ENTRY(input_string) RT_ENTRY(line_input)
    RT_ENTRY(cint) RT_ENTRY(int) RT_ENTRY(fix) RT_ENTRY(abs) RT_ENTRY(sgn) RT_ENTRY(sqr) RT_ENTRY(sin)
    RT_ENTRY(cos) RT_ENTRY(tan) RT_ENTRY(atn) RT_ENTRY(exp) RT_ENTRY(log) RT_ENTRY(rnd) RT_ENTRY(randomize)
    RT_ENTRY(timer)
    RT_ENTRY(len) RT_ENTRY(chr) RT_ENTRY(asc) RT_ENTRY(space) RT_ENTRY(string_chr) RT_ENTRY(string_str)
    RT_ENTRY(str_integer) RT_ENTRY(str_double) RT_ENTRY(val) RT_ENTRY(left) RT_ENTRY(right) RT_ENTRY(mid)
    RT_ENTRY(ltrim) RT_ENTRY(rtrim) RT_ENTRY(ucase) RT_ENTRY(lcase) RT_ENTRY(instr) RT_ENTRY(hex)
    RT_ENTRY(oct) RT_ENTRY(mid_assign) RT_ENTRY(fixstr) RT_ENTRY(mkd) RT_ENTRY(cvd) RT_ENTRY(mks) RT_ENTRY(cvs) RT_ENTRY(mki)
    RT_ENTRY(cvi) RT_ENTRY(mkl) RT_ENTRY(cvl) RT_ENTRY(date) RT_ENTRY(time)
    RT_ENTRY(dim) RT_ENTRY(array_preserve) RT_ENTRY(array_reset) RT_ENTRY(index) RT_ENTRY(lbound) RT_ENTRY(ubound) RT_ENTRY(array_count) RT_ENTRY(array_subscript)
    RT_ENTRY(read_number) RT_ENTRY(read_string) RT_ENTRY(restore)
    RT_ENTRY(open) RT_ENTRY(close)
    ZEND_NS_FALIAS("PASIC\\Runtime", field, pasic_rt_field, arginfo_pasic_field)
    RT_ENTRY(get) RT_ENTRY(put) RT_ENTRY(get_bytes) RT_ENTRY(put_bytes) RT_ENTRY(seek)
    RT_ENTRY(seek_position) RT_ENTRY(loc) RT_ENTRY(input_chars)
    ZEND_NS_FALIAS("PASIC\\Runtime", lset, pasic_rt_lset, arginfo_pasic_lset)
    ZEND_NS_FALIAS("PASIC\\Runtime", rset, pasic_rt_rset, arginfo_pasic_lset)
    RT_ENTRY(eof) RT_ENTRY(lof) RT_ENTRY(freefile) RT_ENTRY(kill)
    RT_ENTRY(name) RT_ENTRY(mkdir) RT_ENTRY(rmdir) RT_ENTRY(chdir) RT_ENTRY(files) RT_ENTRY(lock)
    RT_ENTRY(file_width) RT_ENTRY(fileattr)
    RT_ENTRY(varptr_string) RT_ENTRY(varptr_number) RT_ENTRY(mksmbf) RT_ENTRY(cvsmbf) RT_ENTRY(mkdmbf) RT_ENTRY(cvdmbf)
    RT_ENTRY(environ) RT_ENTRY(sleep) RT_ENTRY(fre) RT_ENTRY(trace) RT_ENTRY(trace_line)
    RT_ENTRY(program_init) RT_ENTRY(on_error_goto) RT_ENTRY(raise) RT_ENTRY(err) RT_ENTRY(erl)
    RT_ENTRY(err_description) RT_ENTRY(end_program) RT_ENTRY(error_trap) RT_ENTRY(error_catch) RT_ENTRY(error_clear)
    RT_ENTRY(cls) RT_ENTRY(color) RT_ENTRY(screen)
    PHP_FE(pasic_version, arginfo_pasic_version)
    PHP_FE_END
};

// Console capability: registered only when the SAPI is the CLI.
static const zend_function_entry pasic_console_functions[] = {
    RT_ENTRY(locate) RT_ENTRY(width) RT_ENTRY(view_print)
    RT_ENTRY(beep) RT_ENTRY(inkey) RT_ENTRY(screen_at) RT_ENTRY(printer_width) RT_ENTRY(lpos) RT_ENTRY(csrlin) RT_ENTRY(pos) RT_ENTRY(peek) RT_ENTRY(poke)
    RT_ENTRY(def_seg) RT_ENTRY(varseg) RT_ENTRY(varptr) RT_ENTRY(call_absolute)
    RT_ENTRY(play) RT_ENTRY(sound) RT_ENTRY(play_count)
    PHP_FE_END
};

// ------------------------------------------------------------- module

namespace {

bool is_pasic_file(const zend_string* filename) {
    std::string_view name(ZSTR_VAL(filename), ZSTR_LEN(filename));
    if (name.size() < 4) return false;
    std::string_view ext = name.substr(name.size() - 4);
    return ext[0] == '.' && (ext[1] | 0x20) == 'b' && (ext[2] | 0x20) == 'a' && (ext[3] | 0x20) == 's';
}

// Mirrors compile_file()/open_file_for_scanning() in the PHP scanner.
zend_op_array* pasic_compile_file(zend_file_handle* file_handle, int type) {
    if (!file_handle->filename || !is_pasic_file(file_handle->filename)) {
        return previous_compile_file(file_handle, type);
    }
    char* buf = nullptr;
    size_t len = 0;
    if (zend_stream_fixup(file_handle, &buf, &len) == FAILURE) {
        // Still add it to open_files so destroy_file_handle works.
        zend_llist_add_element(&CG(open_files), file_handle);
        file_handle->in_list = 1;
        if (!EG(exception)) {
            zend_message_dispatcher(type == ZEND_REQUIRE ? ZMSG_FAILED_REQUIRE_FOPEN : ZMSG_FAILED_INCLUDE_FOPEN,
                                    ZSTR_VAL(file_handle->filename));
        }
        return nullptr;
    }
    zend_llist_add_element(&CG(open_files), file_handle);
    file_handle->in_list = 1;

    zend_string* path = file_handle->opened_path ? file_handle->opened_path : file_handle->filename;
    pasic::ir::LowerOptions options;
    options.console = console_capability();
    options.graphics = pasic::zend_host::graphics_capability();
    options.php_constant = pasic::zend_host::compile_time_constant;
    return pasic::zend_backend::compile(std::string_view(buf, len), path, options, pasic::zend_host::source_reader());
}

// Leaves the alternate screen before PHP prints an error.
void pasic_error_cb(int type, zend_string* file, const uint32_t line, zend_string* message) {
    if (rt::terminal::active() &&
        (type & (E_ERROR | E_CORE_ERROR | E_COMPILE_ERROR | E_USER_ERROR | E_RECOVERABLE_ERROR | E_PARSE))) {
        shutdown_console();
    }
    previous_error_cb(type, file, line, message);
}

}  // namespace

PHP_INI_BEGIN()
    STD_PHP_INI_ENTRY("pasic.console", "auto", PHP_INI_ALL, OnUpdateString, console, zend_pasic_globals, pasic_globals)
    STD_PHP_INI_ENTRY("pasic.lpt1", "", PHP_INI_ALL, OnUpdateString, lpt1, zend_pasic_globals, pasic_globals)
    STD_PHP_INI_ENTRY("pasic.audio", "auto", PHP_INI_ALL, OnUpdateString, audio, zend_pasic_globals, pasic_globals)
PHP_INI_END()

static PHP_GINIT_FUNCTION(pasic) {
#if defined(COMPILE_DL_PASIC) && defined(ZTS)
    ZEND_TSRMLS_CACHE_UPDATE();
#endif
    pasic_globals->state = nullptr;
    pasic_globals->console = nullptr;
    pasic_globals->lpt1 = nullptr;
    pasic_globals->audio = nullptr;
}

static PHP_MINIT_FUNCTION(pasic) {
    REGISTER_INI_ENTRIES();
    zend_class_entry ce;
    INIT_CLASS_ENTRY(ce, "PasicError", nullptr);
    pasic_error_ce = zend_register_internal_class_ex(&ce, zend_ce_error);
    pasic::zend_host::error_class = pasic_error_ce;
    pasic::zend_host::register_interop_classes();
    pasic::zend_host::register_record_class();
    zend_register_functions(nullptr, pasic::zend_host::interop_functions, nullptr, type);
    zend_register_functions(nullptr, pasic::zend_host::record_functions, nullptr, type);
    zend_register_functions(nullptr, pasic::zend_host::graphics_functions, nullptr, type);
    pasic::zend_host::graphics_startup();
    if (is_cli()) {
        zend_register_functions(nullptr, pasic_console_functions, nullptr, type);
        previous_error_cb = zend_error_cb;
        zend_error_cb = pasic_error_cb;
    }
    previous_compile_file = zend_compile_file;
    zend_compile_file = pasic_compile_file;
    return SUCCESS;
}

static PHP_MSHUTDOWN_FUNCTION(pasic) {
    if (zend_compile_file == pasic_compile_file) zend_compile_file = previous_compile_file;
    if (zend_error_cb == pasic_error_cb) zend_error_cb = previous_error_cb;
    UNREGISTER_INI_ENTRIES();
    return SUCCESS;
}

static PHP_RINIT_FUNCTION(pasic) {
#if defined(COMPILE_DL_PASIC) && defined(ZTS)
    ZEND_TSRMLS_CACHE_UPDATE();
#endif
    PASIC_G(state) = new HostState();
    pasic::zend_host::records_request_start();
    return SUCCESS;
}

static PHP_RSHUTDOWN_FUNCTION(pasic) {
    shutdown_speaker();
    shutdown_console();
    pasic::zend_host::graphics_request_end();
    delete PASIC_G(state);
    PASIC_G(state) = nullptr;
    pasic::zend_host::records_request_end();
    return SUCCESS;
}

static PHP_MINFO_FUNCTION(pasic) {
    php_info_print_table_start();
    php_info_print_table_row(2, "PASIC support", "enabled");
    php_info_print_table_row(2, "Version", PHP_PASIC_VERSION);
    php_info_print_table_row(2, "Console capability", console_capability() ? "yes" : "no");
    php_info_print_table_row(2, "Graphics capability", pasic::zend_host::graphics_capability() ? "yes" : "no");
    php_info_print_table_row(2, "Audio library", rt::audio_library().c_str());
    php_info_print_table_end();
    DISPLAY_INI_ENTRIES();
}

// gd, when loaded, starts first: MINIT looks up its image helper.
static const zend_module_dep pasic_deps[] = {
    ZEND_MOD_OPTIONAL("gd")
    ZEND_MOD_END
};

zend_module_entry pasic_module_entry = {
    STANDARD_MODULE_HEADER_EX,
    nullptr,
    pasic_deps,
    "pasic",
    pasic_functions,
    PHP_MINIT(pasic),
    PHP_MSHUTDOWN(pasic),
    PHP_RINIT(pasic),
    PHP_RSHUTDOWN(pasic),
    PHP_MINFO(pasic),
    PHP_PASIC_VERSION,
    PHP_MODULE_GLOBALS(pasic),
    PHP_GINIT(pasic),
    nullptr,
    nullptr,
    STANDARD_MODULE_PROPERTIES_EX,
};

#ifdef COMPILE_DL_PASIC
#ifdef ZTS
ZEND_TSRMLS_CACHE_DEFINE()
#endif
ZEND_GET_MODULE(pasic)
#endif
