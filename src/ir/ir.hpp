#pragma once
// Backend-independent intermediate representation (DESIGN.md sections 3.3, 19).
//
// A module is a set of functions (module-level code, SUBs and FUNCTIONs, and
// the error-handler entry). Each function is linear three-address code with
// labels. Every instruction is typed: semantic decisions (QuickBASIC type
// rules, conversions, -1 for true) are made while lowering, so backends
// translate instructions one by one.
//
// Invariants backends may rely on:
//  - A Temp is defined by exactly one instruction and used by exactly one
//    later instruction (Zend TMP/VAR semantics). Values used more than once
//    live in variables, possibly hidden ones.
//  - Operands of arithmetic, comparison, and bitwise instructions already
//    have the types the instruction expects; no implicit conversions.
//  - String comparisons have been lowered to StrCmp plus an integer
//    comparison.

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "common/diagnostic.hpp"

namespace pasic::ir {

enum class Type : std::uint8_t {
    Integer,  // platform integer
    Double,
    String,
    Bool,     // result of a comparison; only used for branching or BoolToInt
    Array,    // a PASIC array (variables and array arguments only)
    Record,   // a TYPE record value
};

std::string_view type_name(Type t);

struct Value {
    enum class Kind : std::uint8_t { None, Var, Temp, Int, Double, String };
    Kind kind = Kind::None;
    Type type = Type::Integer;
    std::uint32_t index = 0;  // Var or Temp number
    std::int64_t int_value = 0;
    double double_value = 0.0;
    std::string string_value;

    static Value none() { return {}; }
    static Value var(std::uint32_t index, Type type) { return {Kind::Var, type, index, 0, 0.0, {}}; }
    static Value temp(std::uint32_t index, Type type) { return {Kind::Temp, type, index, 0, 0.0, {}}; }
    static Value of_int(std::int64_t v) { return {Kind::Int, Type::Integer, 0, v, 0.0, {}}; }
    static Value of_double(double v) { return {Kind::Double, Type::Double, 0, 0, v, {}}; }
    static Value of_string(std::string v) { return {Kind::String, Type::String, 0, 0, 0.0, std::move(v)}; }

    bool is_constant() const { return kind == Kind::Int || kind == Kind::Double || kind == Kind::String; }
    bool is_none() const { return kind == Kind::None; }
};

// A storage location: a variable, or an element inside it reached through
// `path` (array keys and record field names). Path values are constants or
// single-use temps.
struct Place {
    Value base;  // Kind::Var
    std::vector<Value> path;
};

// Operations implemented by the runtime library or the host, named
// abstractly; each backend maps them to its own calls. `chan` arguments are
// output/input channels: 0 the screen (host output stream), -1 the printer,
// n > 0 file number n.
#define PASIC_RUNTIME_FUNCTIONS(X)                                                         \
    /* PRINT, LPRINT, PRINT #, WRITE */                                                    \
    X(PrintString, "print_string")    /* (chan, s) */                                      \
    X(PrintInteger, "print_integer")  /* (chan, i) number with leading/trailing space */   \
    X(PrintDouble, "print_double")    /* (chan, d) */                                      \
    X(PrintZone, "print_zone")        /* (chan) ',' */                                     \
    X(PrintNewline, "print_newline")  /* (chan) */                                         \
    X(PrintTab, "print_tab")          /* (chan, col) TAB(col) */                           \
    X(PrintSpc, "print_spc")          /* (chan, n) SPC(n) */                               \
    X(UsingBegin, "using_begin")      /* (chan, format) PRINT USING */                     \
    X(UsingNumber, "using_number")    /* (chan, d) */                                      \
    X(UsingString, "using_string")    /* (chan, s) */                                      \
    X(UsingEnd, "using_end")          /* (chan) trailing literal text */                   \
    X(WriteString, "write_string")    /* (chan, s) quoted */                               \
    X(WriteNumber, "write_number")    /* (chan, d) */                                      \
    X(WriteSeparator, "write_separator") /* (chan) ',' */                                  \
    /* INPUT, LINE INPUT */                                                                \
    X(InputBegin, "input_begin")      /* (prompt, question_mark) keyboard: read a line */  \
    X(InputNumber, "input_number")    /* (chan) -> d */                                    \
    X(InputString, "input_string")    /* (chan) -> s */                                    \
    X(LineInput, "line_input")        /* (chan) -> s */                                    \
    /* numbers */                                                                          \
    X(CInt, "cint")                   /* (d) -> i, round half to even, error 6 */          \
    X(IntDiv, "intdiv")               /* (i, i) -> i, truncating, error 11 on zero */      \
    X(StrCmp, "strcmp")               /* (s, s) -> i <0, 0, >0 by bytes */                 \
    X(Int, "int")                     /* (d) -> d floor */                                 \
    X(Fix, "fix")                     /* (d) -> d truncate */                              \
    X(Abs, "abs")                     /* (n) -> n same type */                             \
    X(Sgn, "sgn")                     /* (d) -> i */                                       \
    X(Sqr, "sqr")                     /* (d) -> d */                                       \
    X(Sin, "sin")                                                                          \
    X(Cos, "cos")                                                                          \
    X(Tan, "tan")                                                                          \
    X(Atn, "atn")                                                                          \
    X(Exp, "exp")                                                                          \
    X(Log, "log")                                                                          \
    X(Rnd, "rnd")                     /* (d) -> d */                                       \
    X(Randomize, "randomize")         /* (d) */                                            \
    X(Timer, "timer")                 /* () -> d */                                        \
    /* strings */                                                                          \
    X(Len, "len")                     /* (s) -> i */                                       \
    X(Chr, "chr")                     /* (i) -> s */                                       \
    X(Asc, "asc")                     /* (s) -> i */                                       \
    X(Space, "space")                 /* (i) -> s */                                       \
    X(StringChr, "string_chr")        /* (n, code) -> s  STRING$(n, 65) */                 \
    X(StringStr, "string_str")        /* (n, s) -> s     STRING$(n, "A") */                \
    X(StrInteger, "str_integer")      /* (i) -> s  STR$ */                                 \
    X(StrDouble, "str_double")        /* (d) -> s */                                       \
    X(Val, "val")                     /* (s) -> d */                                       \
    X(Left, "left")                   /* (s, n) -> s */                                    \
    X(Right, "right")                 /* (s, n) -> s */                                    \
    X(Mid, "mid")                     /* (s, start, len or -1) -> s */                     \
    X(LTrim, "ltrim")                 /* (s) -> s */                                       \
    X(RTrim, "rtrim")                 /* (s) -> s */                                       \
    X(UCase, "ucase")                 /* (s) -> s */                                       \
    X(LCase, "lcase")                 /* (s) -> s */                                       \
    X(InStr, "instr")                 /* (start, s, find) -> i */                          \
    X(Hex, "hex")                     /* (i) -> s */                                       \
    X(Oct, "oct")                     /* (i) -> s */                                       \
    X(FixStr, "fixstr")               /* (s, n) -> s padded with spaces / truncated */     \
    X(Mkd, "mkd")                     /* (d) -> s 8-byte IEEE */                           \
    X(Cvd, "cvd")                     /* (s) -> d */                                       \
    X(Mks, "mks")                     /* (d) -> s 4-byte IEEE */                           \
    X(Cvs, "cvs")                     /* (s) -> d */                                       \
    X(Mki, "mki")                     /* (i) -> s 2-byte */                                \
    X(Cvi, "cvi")                     /* (s) -> i */                                       \
    X(Mkl, "mkl")                     /* (i) -> s 4-byte */                                \
    X(Cvl, "cvl")                     /* (s) -> i */                                       \
    X(Date, "date")                   /* () -> s mm-dd-yyyy */                             \
    X(Time, "time")                   /* () -> s hh:mm:ss */                               \
    /* arrays and records */                                                               \
    X(Dim, "dim")                     /* (default, lower1, upper1, ...) -> array */        \
    X(Index, "index")                 /* (array, i1, ...) -> key, error 9 if out of range */ \
    X(LBound, "lbound")               /* (array, dim) -> i */                              \
    X(UBound, "ubound")               /* (array, dim) -> i */                              \
    X(RecordNew, "record_new")        /* (spec) -> record */                               \
    /* DATA */                                                                             \
    X(ReadNumber, "read_number")      /* () -> d */                                        \
    X(ReadString, "read_string")      /* () -> s */                                        \
    X(Restore, "restore")             /* (index) */                                        \
    /* files */                                                                            \
    X(Open, "open")                   /* (path, mode, number, record_length) */            \
    X(Close, "close")                 /* (number) 0: all */                                \
    X(Field, "field")                 /* (number, offset, width, &var) */                  \
    X(Get, "get")                     /* (number, record or -1) */                         \
    X(Put, "put")                     /* (number, record or -1) */                         \
    X(Lset, "lset")                   /* (&var, s) */                                      \
    X(Rset, "rset")                   /* (&var, s) */                                      \
    X(Eof, "eof")                     /* (number) -> i */                                  \
    X(Lof, "lof")                     /* (number) -> i */                                  \
    X(FreeFile, "freefile")           /* () -> i */                                        \
    X(Kill, "kill")                   /* (path) */                                         \
    /* errors and program control */                                                       \
    X(OnErrorGoto, "on_error_goto")   /* (entry) 0: disable */                             \
    X(Raise, "raise")                 /* (code) ERROR n */                                 \
    X(Err, "err")                     /* () -> i */                                        \
    X(Erl, "erl")                     /* () -> i */                                        \
    X(ErrDescription, "err_description") /* () -> s  ERR$ */                               \
    X(EndProgram, "end_program")      /* () END outside module-level code */               \
    /* console capability (PHP CLI only) */                                                \
    X(Cls, "cls")                     /* (mode or -1) */                                   \
    X(Locate, "locate")               /* (row, col, cursor) -1: unchanged */               \
    X(Color, "color")                 /* (fg, bg) -1: unchanged */                         \
    X(Screen, "screen")               /* (mode) */                                         \
    X(Width, "width")                 /* (cols, rows) -1: unchanged */                     \
    X(ViewPrint, "view_print")        /* (top, bottom) 0, 0: whole screen */               \
    X(Beep, "beep")                   /* () */                                             \
    X(Inkey, "inkey")                 /* () -> s */                                        \
    X(Csrlin, "csrlin")               /* () -> i */                                        \
    X(Pos, "pos")                     /* () -> i */                                        \
    X(Peek, "peek")                   /* (address) -> i  emulated DOS memory */            \
    X(Poke, "poke")                   /* (address, byte) */                                \
    X(DefSeg, "def_seg")              /* (segment or -1) */                                \
    X(VarSeg, "varseg")               /* (variable name) -> i */                           \
    X(VarPtr, "varptr")               /* (variable name, byte offset) -> i */              \
    X(CallAbsolute, "call_absolute")  /* (offset) run emulated x86 code */                \
    X(Play, "play")                   /* (music) PLAY macro language */                    \
    X(Sound, "sound")                 /* (frequency, ticks) */                             \
    X(PlayCount, "play_count")        /* (n) -> i  PLAY(n): notes in background queue */

enum class RuntimeFn : std::uint8_t {
#define PASIC_X(id, name) id,
    PASIC_RUNTIME_FUNCTIONS(PASIC_X)
#undef PASIC_X
};

std::string_view runtime_fn_name(RuntimeFn fn);

enum class Op : std::uint8_t {
    Assign,       // var result = a (scalar, array, or record value)
    Add, Sub, Mul, Div, Pow, Mod,   // result = a op b  (numeric)
    Concat,       // result = a + b (strings)
    Neg,          // result = -a
    BitAnd, BitOr, BitXor,          // integer bitwise
    BitNot,       // result = NOT a (integer)
    CmpEq, CmpNe, CmpLt, CmpLe, CmpGt, CmpGe,  // numeric; result Bool
    BoolToInt,    // result = a ? -1 : 0
    ToDouble,     // result = (double)a, a integer
    Load,         // result = place (non-empty path)
    Store,        // place (non-empty path) = a
    Call,         // [result =] fn(args...)
    CallUser,     // [result =] module.procedures[callee](args...), arguments by reference
    Return,       // return from a procedure: a = FUNCTION value, handler resume mode, or none
    Jump,         // goto label
    JumpIfFalse,  // if a is false/zero goto label
    JumpIfTrue,   // if a is true/non-zero goto label
    Switch,       // integer a: goto cases[a], else goto label
    Gosub,        // push return site a (int), goto label
    GosubReturn,  // pop a return site and jump to fn.gosub_returns[site]
    StmtMark,     // a (int): index into fn.resume_points of the statement starting here
    Label,        // label:
    End,          // end of module-level code (main only)
};

std::string_view op_name(Op op);

struct Arg {
    Value value;                // by value (runtime calls only)
    std::optional<Place> ref;   // by reference
};

struct Instr {
    Instr() = default;
    explicit Instr(Op o, SourceLocation l = {}) : op(o), loc(l) {}

    Op op = Op::End;
    Value result;
    Value a;
    Value b;
    std::uint32_t label = 0;  // Jump*, Label, Switch default, Gosub target
    RuntimeFn fn{};           // Call
    std::uint32_t callee = 0; // CallUser
    std::vector<Arg> args;    // Call, CallUser
    Place place;              // Load, Store
    std::vector<std::pair<std::int64_t, std::uint32_t>> cases;  // Switch
    SourceLocation loc;
};

struct Variable {
    std::string name;      // canonical name, e.g. "COUNT%", "ACCOUNT()"; hidden names start with '.'
    Type type;
    bool hidden = false;   // compiler-generated (FOR limits, argument temporaries, ...)
    bool global = false;   // module-level storage shared between functions, bound by name
    Type element = Type::Integer;  // for arrays
    // STATIC: keeps its value between calls of the procedure. Private to the
    // procedure; starts as 0 / "" when the module starts (backends initialize
    // static scalars then). Arrays and records are set up by guarded
    // prologue code that runs on the first call.
    bool is_static = false;
};

// Where execution continues after an error at statement `id` (RESUME / RESUME NEXT).
struct ResumePoint {
    std::uint32_t start;
    std::uint32_t next;
};

struct Function {
    enum class Kind : std::uint8_t { Main, Sub, Function, Handler };
    Kind kind = Kind::Main;
    std::string name;  // PASIC name: "BOX", "TRIM$"; "" for main, ".handler" for the handler
    std::vector<Variable> vars;
    // vars[0 .. params.size()) are the parameters; true = by reference.
    std::vector<bool> params;
    std::optional<std::uint32_t> result_var;  // FUNCTION value
    Type result_type = Type::Integer;
    std::uint32_t temp_count = 0;
    std::uint32_t label_count = 0;
    std::vector<Instr> code;
    // ON ERROR support: errors inside this function are trapped and resumed
    // at resume_points (indexed by StmtMark ids).
    bool traps_errors = false;
    std::vector<ResumePoint> resume_points;
    std::vector<std::uint32_t> gosub_returns;  // label per Gosub site
    // Main only: targets of `RESUME label`, resume mode 2 + index.
    std::vector<std::uint32_t> resume_labels;
    SourceLocation loc;
    SourceLocation end_loc;
};

struct Module {
    Function main;
    std::vector<Function> procedures;
    // ON ERROR handler entry (a copy of the module-level code entered at a
    // handler label; parameter 0 is the handler number). Present when the
    // program uses ON ERROR GOTO.
    std::optional<Function> handler;
    // DATA items in source order: each is a tag ('S' quoted, 'U' unquoted),
    // the text, and a NUL byte.
    std::string data;
};

// Text dump for `pasic --ir` and the golden tests.
std::string print(const Module& module);

}  // namespace pasic::ir
