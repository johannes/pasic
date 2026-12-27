#pragma once
// Backend-independent intermediate representation (DESIGN.md sections 3.3, 19).
//
// Linear three-address code with labels. Every instruction is typed:
// semantic decisions (QuickBASIC type rules, conversions, -1 for true) are
// made while lowering, so backends translate instructions one by one.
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
#include <string>
#include <vector>

#include "common/diagnostic.hpp"

namespace pasic::ir {

enum class Type : std::uint8_t {
    Integer,  // platform integer
    Double,
    String,
    Bool,     // result of a comparison; only used for branching or BoolToInt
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

// Operations implemented by the runtime library or the host, named
// abstractly; each backend maps them to its own calls.
enum class RuntimeFn : std::uint8_t {
    PrintString,   // (string)        PRINT item
    PrintInteger,  // (integer)       PRINT item, QuickBASIC number format
    PrintDouble,   // (double)        PRINT item, QuickBASIC number format
    PrintZone,     // ()              PRINT ',' : advance to next 14-column zone
    PrintNewline,  // ()              end of PRINT without trailing ';' or ','
    CInt,          // (double) -> integer, round half to even, overflow error
    IntDiv,        // (integer, integer) -> integer, truncating, error on zero
    StrCmp,        // (string, string) -> integer <0, 0, >0 by bytes
};

std::string_view runtime_fn_name(RuntimeFn fn);

enum class Op : std::uint8_t {
    Assign,       // var result = a
    Add, Sub, Mul, Div, Pow, Mod,   // result = a op b  (numeric)
    Concat,       // result = a + b (strings)
    Neg,          // result = -a
    BitAnd, BitOr, BitXor,          // integer bitwise
    BitNot,       // result = NOT a (integer)
    CmpEq, CmpNe, CmpLt, CmpLe, CmpGt, CmpGe,  // numeric; result Bool
    BoolToInt,    // result = a ? -1 : 0
    ToDouble,     // result = (double)a, a integer
    Call,         // [result =] fn(args...)
    Jump,         // goto label
    JumpIfFalse,  // if a is false/zero goto label
    JumpIfTrue,   // if a is true/non-zero goto label
    Label,        // label:
    End,          // end of program
};

std::string_view op_name(Op op);

struct Instr {
    Instr() = default;
    explicit Instr(Op o, SourceLocation l = {}) : op(o), loc(l) {}

    Op op = Op::End;
    Value result;
    Value a;
    Value b;
    std::uint32_t label = 0;  // Jump*, Label
    RuntimeFn fn{};           // Call
    std::vector<Value> args;  // Call
    SourceLocation loc;
};

struct Variable {
    std::string name;     // canonical name, e.g. "COUNT%"; hidden names start with '.'
    Type type;
    bool hidden = false;  // compiler-generated (FOR limits, ...)
};

struct Function {
    std::vector<Variable> vars;
    std::uint32_t temp_count = 0;
    std::uint32_t label_count = 0;
    std::vector<Instr> code;
};

struct Module {
    Function main;
};

// Text dump for `pasic --ir` and the golden tests.
std::string print(const Module& module);

}  // namespace pasic::ir
