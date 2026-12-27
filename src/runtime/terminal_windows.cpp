// Windows terminal handling for the console capability (the counterpart of
// the POSIX code in terminal.cpp): raw keyboard input and ANSI output on
// the Windows console.
//
// The console is switched to virtual-terminal mode in both directions:
// output understands the same ANSI sequences as POSIX terminals, and keys
// arrive as the same escape sequences (arrows "\x1b[A", ...), so the
// runtime's KeyDecoder works unchanged. Both code pages are UTF-8, which is
// what the Console renders (CP437 is translated to UTF-8).
//
// A plain translation unit with a C interface, so it can be compiled (or
// syntax-checked) with a Windows toolchain without the C++ std module.

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>

#include <cstddef>
#include <cstring>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif

extern "C" void pasic_terminal_restore();

namespace {

HANDLE in_handle() { return GetStdHandle(STD_INPUT_HANDLE); }
HANDLE out_handle() { return GetStdHandle(STD_OUTPUT_HANDLE); }

DWORD saved_in_mode = 0;
DWORD saved_out_mode = 0;
UINT saved_in_cp = 0;
UINT saved_out_cp = 0;
bool have_in_mode = false;
bool have_out_mode = false;
bool entered = false;
char leave_seq[64];
std::size_t leave_len = 0;

void write_all(const char* p, std::size_t n) {
    HANDLE out = out_handle();
    while (n > 0) {
        DWORD written = 0;
        if (!WriteFile(out, p, static_cast<DWORD>(n), &written, nullptr) || written == 0) return;
        p += written;
        n -= written;
    }
}

BOOL WINAPI on_ctrl(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) pasic_terminal_restore();
    return FALSE;  // let the default handler end the process
}

bool is_console(HANDLE h) {
    DWORD mode;
    return GetConsoleMode(h, &mode) != 0;
}

// True if a key press with a character is waiting; other console events
// (key releases, focus, mouse, resizing) are discarded.
bool console_key_waiting(HANDLE in) {
    for (;;) {
        INPUT_RECORD rec;
        DWORD n = 0;
        if (!PeekConsoleInputW(in, &rec, 1, &n) || n == 0) return false;
        if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown && rec.Event.KeyEvent.uChar.UnicodeChar != 0) {
            return true;
        }
        ReadConsoleInputW(in, &rec, 1, &n);
    }
}

}  // namespace

extern "C" {

int pasic_terminal_is_tty(int fd) { return _isatty(fd) ? 1 : 0; }

void pasic_terminal_enter(const char* enter_seq, std::size_t enter_len, const char* leave, std::size_t leave_size) {
    if (entered) return;
    leave_len = leave_size < sizeof leave_seq ? leave_size : 0;
    std::memcpy(leave_seq, leave, leave_len);
    HANDLE in = in_handle();
    HANDLE out = out_handle();
    saved_in_cp = GetConsoleCP();
    saved_out_cp = GetConsoleOutputCP();
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
    if (GetConsoleMode(in, &saved_in_mode)) {
        DWORD mode = saved_in_mode;
        mode &= ~static_cast<DWORD>(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT);
        mode |= ENABLE_PROCESSED_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT;  // Ctrl-C still signals
        have_in_mode = SetConsoleMode(in, mode) != 0;
    }
    if (GetConsoleMode(out, &saved_out_mode)) {
        have_out_mode =
            SetConsoleMode(out, saved_out_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING |
                                    DISABLE_NEWLINE_AUTO_RETURN) != 0;
    }
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    write_all(enter_seq, enter_len);
    entered = true;
}

void pasic_terminal_restore() {
    if (!entered) return;
    entered = false;
    write_all(leave_seq, leave_len);
    if (have_in_mode) SetConsoleMode(in_handle(), saved_in_mode);
    if (have_out_mode) SetConsoleMode(out_handle(), saved_out_mode);
    have_in_mode = have_out_mode = false;
    if (saved_in_cp) SetConsoleCP(saved_in_cp);
    if (saved_out_cp) SetConsoleOutputCP(saved_out_cp);
    SetConsoleCtrlHandler(on_ctrl, FALSE);
}

int pasic_terminal_active() { return entered ? 1 : 0; }

// Reads available stdin bytes into buf (up to cap), waiting up to
// timeout_ms for the first. *got receives the count. Returns 0 at end of
// input, 1 otherwise.
int pasic_terminal_read(char* buf, std::size_t cap, std::size_t* got, int timeout_ms) {
    *got = 0;
    HANDLE in = in_handle();
    DWORD wait = timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms);
    if (is_console(in)) {
        DWORD start = GetTickCount();
        while (!console_key_waiting(in)) {
            DWORD elapsed = GetTickCount() - start;
            if (wait != INFINITE && elapsed >= wait) return 1;
            if (WaitForSingleObject(in, wait == INFINITE ? INFINITE : wait - elapsed) != WAIT_OBJECT_0) return 1;
        }
    } else if (GetFileType(in) == FILE_TYPE_PIPE) {
        DWORD start = GetTickCount();
        for (;;) {
            DWORD avail = 0;
            if (!PeekNamedPipe(in, nullptr, 0, nullptr, &avail, nullptr)) {
                return GetLastError() == ERROR_BROKEN_PIPE ? 0 : 1;
            }
            if (avail > 0) break;
            if (wait != INFINITE && GetTickCount() - start >= wait) return 1;
            Sleep(5);
        }
    }
    DWORD n = 0;
    if (!ReadFile(in, buf, static_cast<DWORD>(cap), &n, nullptr)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : 1;
    }
    if (n == 0) return 0;
    *got = n;
    return 1;
}

}  // extern "C"

#endif  // _WIN32
