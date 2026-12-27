// Terminal handling: POSIX here; on Windows the functions forward to
// terminal_windows.cpp.

module;
#ifdef _WIN32
#include <stddef.h>
extern "C" {
int pasic_terminal_is_tty(int fd);
void pasic_terminal_enter(const char* enter, size_t enter_len, const char* leave, size_t leave_len);
void pasic_terminal_restore();
int pasic_terminal_active();
int pasic_terminal_read(char* buf, size_t cap, size_t* got, int timeout_ms);
}
#else
#include <errno.h>

#include <poll.h>
#include <signal.h>
#include <termios.h>
#include <unistd.h>
#endif

module pasic.runtime;

import std;

import :terminal;

namespace pasic::runtime::terminal {

#ifdef _WIN32

bool is_tty(int fd) { return pasic_terminal_is_tty(fd) != 0; }
void enter(std::string_view enter_seq, std::string_view leave) {
    pasic_terminal_enter(enter_seq.data(), enter_seq.size(), leave.data(), leave.size());
}
void restore() { pasic_terminal_restore(); }
bool active() { return pasic_terminal_active() != 0; }
bool read(std::string& out, int timeout_ms) {
    char buf[256];
    size_t got = 0;
    int more = pasic_terminal_read(buf, sizeof buf, &got, timeout_ms);
    out.append(buf, got);
    return more != 0;
}

#else

namespace {

struct termios saved;
bool raw = false;
bool entered = false;
char leave_seq[64];
std::size_t leave_len = 0;
struct sigaction previous_int;
struct sigaction previous_term;

void write_all(const char* p, std::size_t n) {
    while (n > 0) {
        ssize_t w = ::write(STDOUT_FILENO, p, n);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return;
        }
        p += w;
        n -= static_cast<std::size_t>(w);
    }
}

// Async-signal-safe: only write() and tcsetattr().
void on_signal(int sig) {
    restore();
    sigaction(SIGINT, &previous_int, nullptr);
    sigaction(SIGTERM, &previous_term, nullptr);
    ::raise(sig);
}

}  // namespace

bool is_tty(int fd) { return ::isatty(fd) == 1; }

void enter(std::string_view enter_seq, std::string_view leave) {
    if (entered) return;
    leave_len = leave.size() < sizeof leave_seq ? leave.size() : 0;
    std::memcpy(leave_seq, leave.data(), leave_len);
    if (is_tty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &saved) == 0) {
        struct termios t = saved;
        t.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        t.c_iflag &= static_cast<tcflag_t>(~(ICRNL | IXON));
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        raw = tcsetattr(STDIN_FILENO, TCSANOW, &t) == 0;
    }
    struct sigaction sa {};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, &previous_int);
    sigaction(SIGTERM, &sa, &previous_term);
    write_all(enter_seq.data(), enter_seq.size());
    entered = true;
}

void restore() {
    if (!entered) return;
    write_all(leave_seq, leave_len);
    if (raw) tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    raw = false;
    entered = false;
}

bool active() { return entered; }

bool read(std::string& out, int timeout_ms) {
    struct pollfd p {STDIN_FILENO, POLLIN, 0};
    int r = ::poll(&p, 1, timeout_ms);
    if (r <= 0) return true;
    char buf[256];
    ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
    if (n == 0) return false;
    if (n < 0) return errno == EAGAIN || errno == EINTR;
    out.append(buf, static_cast<std::size_t>(n));
    return true;
}

#endif  // _WIN32

}  // namespace pasic::runtime::terminal
