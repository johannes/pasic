// Terminal handling for the console capability: raw keyboard input, the
// alternate screen, and restoring the terminal on exit or Ctrl-C. POSIX
// (termios) in terminal.cpp; Windows console in terminal_windows.cpp.

module;
export module pasic.runtime:terminal;

import std;

export namespace pasic::runtime::terminal {

bool is_tty(int fd);
// Switches stdin to raw mode (no echo, no line buffering; Ctrl-C still
// signals) and writes `enter` to stdout. `leave` is written on restore().
void enter(std::string_view enter, std::string_view leave);
void restore();
bool active();
// Appends available stdin bytes to `out`, waiting up to timeout_ms for the
// first one. Returns false at end of input.
bool read(std::string& out, int timeout_ms);

}  // namespace pasic::runtime::terminal
