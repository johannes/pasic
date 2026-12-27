// IR interpreter (DESIGN.md section 3.3): executes an ir::Module directly,
// for testing the front end without PHP. It is not a production VM.
//
// Its host has no console capability and no PHP: programs are compiled
// with LowerOptions::console = false, and PHP interop raises error 73
// ("Advanced feature unavailable") at run time.

module;
export module pasic.interp;

import std;
import pasic.ir;

export namespace pasic::interp {

struct RunOptions {
    std::string path;               // the program, for messages
    std::vector<std::string> args;  // COMMAND$
};

// Runs the program with standard input and output. Returns the exit
// status: 0, or 255 after an uncaught runtime error (reported on stdout,
// like PHP's CLI does).
int run(const ir::Module& module, const RunOptions& options);

}  // namespace pasic::interp
