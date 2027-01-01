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

module;

#include "ir/runtime_functions.hpp"


export module pasic.ir:ir;

import std;

export import pasic.common;

export namespace pasic::ir {

enum class Type : std::uint8_t {
    Integer,  // platform integer
    Double,
    String,
    Bool,     // result of a comparison; only used for branching or BoolToInt
    Array,    // a PASIC array (variables and array arguments only)
    Record,   // a TYPE record value
    Opaque,   // '@': any PHP value, uninspected (DESIGN.md section 9)
};

std::string_view type_name(Type t);

struct Value {
    enum class Kind : std::uint8_t { None, Var, Temp, Int, Double, String, Null };
    Kind kind = Kind::None;
    Type type = Type::Integer;
    std::uint32_t index = 0;  // Var or Temp number
    std::int64_t int_value = 0;
    double double_value = 0.0;
    std::string string_value;
    // OPTION TYPES QB: the QuickBASIC size of a number, where the lowering
    // knows it: 16 (INTEGER) or 32 (LONG) bits for integers, 32 for a SINGLE.
    // 0: a 64-bit integer or a DOUBLE, or unknown. Not part of the IR's
    // meaning; backends ignore it.
    std::uint8_t width = 0;

    static Value none() { return {}; }
    static Value var(std::uint32_t index, Type type) { return {Kind::Var, type, index, 0, 0.0, {}}; }
    static Value temp(std::uint32_t index, Type type) { return {Kind::Temp, type, index, 0, 0.0, {}}; }
    static Value of_int(std::int64_t v) { return {Kind::Int, Type::Integer, 0, v, 0.0, {}}; }
    static Value of_double(double v) { return {Kind::Double, Type::Double, 0, 0, v, {}}; }
    static Value of_string(std::string v) { return {Kind::String, Type::String, 0, 0, 0.0, std::move(v)}; }
    // The empty opaque value (PHP null).
    static Value null() { return {Kind::Null, Type::Opaque, 0, 0, 0.0, {}}; }

    bool is_constant() const {
        return kind == Kind::Int || kind == Kind::Double || kind == Kind::String || kind == Kind::Null;
    }
    bool is_none() const { return kind == Kind::None; }
};

// A storage location: a variable, or an element inside it reached through
// `path` (array keys and record field names). Path values are constants or
// single-use temps.
struct Place {
    Value base;  // Kind::Var
    std::vector<Value> path;
};


enum class RuntimeFn : std::uint8_t {
#define PASIC_X(id, name) id,
    PASIC_RUNTIME_FUNCTIONS(PASIC_X)
#undef PASIC_X
};

std::string_view runtime_fn_name(RuntimeFn fn);

enum class Op : std::uint8_t {
    Assign,       // var result = a (scalar, array, or record value)
    Add, Sub, Mul, Div, Pow, Mod,   // result = a op b  (numeric)
    IntDiv,       // result = a \ b, integers, truncating; error 11 on zero, 6 on overflow
    Concat,       // result = a + b (strings)
    Neg,          // result = -a
    BitAnd, BitOr, BitXor,          // integer bitwise
    BitNot,       // result = NOT a (integer)
    CmpEq, CmpNe, CmpLt, CmpLe, CmpGt, CmpGe,  // numeric; result Bool
    BoolToInt,    // result = a ? -1 : 0
    ToDouble,     // result = (double)a, a integer
    PhpToString,  // result (string) = a (opaque) as PHP's echo and (string) convert it
    Load,         // result = place (non-empty path)
    Store,        // place (non-empty path) = a
    Call,         // [result =] fn(args...)
    CallUser,     // [result =] module.procedures[callee](args...), arguments by reference
    CallPhp,      // [result (opaque) =] PHP function a (string constant, no leading '\\')(args...);
                  // by-reference args are opaque variables PHP may write to
    CallMethod,   // [result (opaque) =] method b (string) of a (args...), arguments as for CallPhp:
                  // a opaque: an instance method of that object (error 13 if a is not an object);
                  // a string: a static method of the class named a
    CallNew,      // result (opaque) = new object of the class named a (string)(args...), as for CallPhp
    // PHP arrays (designs/PHPARRAYS.md). The keys are args (by value): strings,
    // integers, or opaque values; each walks one level deeper. Containers
    // are arrays and ArrayAccess objects; a string is error 13.
    ItemGet,      // result (opaque) = a[args...]; a missing level gives null, without a warning
    ItemHas,      // result (bool) = isset(a[args...]); never an error
    ItemSet,      // place[args...] = a (opaque, integer, double, or string); missing levels become
                  // arrays; a last key none appends. Error 13 unless place holds an array, an
                  // object, or null
    ItemRemove,   // unset(place[args...]); a missing key is nothing. Error 13 as for ItemSet
    ArrayNew,     // result (opaque) = a new array of args: key, value, key, value, ...; a key none
                  // takes the next index
    // FOREACH over a PHP value (designs/FOREACH.md). The iterator `result`/`a`
    // is a hidden opaque variable that only these operations touch; a
    // backend may keep it elsewhere (Zend: a loop VAR).
    IterBegin,    // iterator result = start iterating a (error 13 unless an array or Traversable);
                  // if there is nothing to iterate, goto label
    IterFetch,    // next element of iterator a into the opaque variables result (value) and
                  // b (key; none: not needed); at the end goto label
    IterEnd,      // release iterator a; b = 1: early, on a jump out of the loop
    Return,       // return from a procedure: a = FUNCTION value, handler resume mode, or none
    Jump,         // goto label
    JumpIfFalse,  // if a is false/zero goto label
    JumpIfTrue,   // if a is true/non-zero goto label
    Switch,       // integer a: goto cases[a], else goto label
    Gosub,        // push return site a (int), goto label
    GosubReturn,  // pop a return site and jump to fn.gosub_returns[site]
    GosubDrop,    // pop a return site without returning (RETURN label); error 3 if there is none
    // Local error handlers (fn.local_trap):
    ResumeAt,     // continue at resume_points[a] (b: 0 its start, 1 the next statement); else Rethrow
    GlobalTrap,   // handle the caught error as a function without a local handler does (ON ERROR GOTO)
    Rethrow,      // throw the caught error on to the caller
    StmtMark,     // a (int): index into fn.resume_points of the statement starting here
    Label,        // label:
    End,          // end of module-level code (main only)
};

std::string_view op_name(Op op);

struct Arg {
    Value value;                // by value (runtime calls only)
    std::optional<Place> ref = {};  // by reference
    // A record passed by reference: a backend whose records are objects
    // (Zend) may pass the object instead of a reference to the place, since
    // record assignments copy fields into the object and never replace it.
    bool record = false;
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
    // A GOSUB inside a FOREACH over a PHP value: RETURN may continue inside
    // that loop from anywhere, so the iterator must live in its variable
    // (a backend's loop-local storage would not be valid on every path).
    bool gosub_in_iteration = false;
    std::vector<ResumePoint> resume_points;
    std::vector<std::uint32_t> gosub_returns;  // label per Gosub site
    // Main only: targets of `RESUME label`, resume mode 2 + index.
    std::vector<std::uint32_t> resume_labels;
    // ON LOCAL ERROR (procedures): a caught error records ERR (error_catch),
    // stores the failing statement's resume-point index in trap_stmt_var,
    // and jumps to the label local_trap, whose code decides with GlobalTrap,
    // Rethrow, or ResumeAt.
    std::optional<std::uint32_t> local_trap;
    std::uint32_t trap_stmt_var = 0;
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
    // Source files by SourceLocation::file: [0] the main file, then the
    // .bas files it loaded (paths as the loader resolved them).
    std::vector<std::string> files;
};

// Text dump for `pasic --ir` and the golden tests.
std::string print(const Module& module);

}  // namespace pasic::ir
