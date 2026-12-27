#include <format>

#include "ir/ir.hpp"

namespace pasic::ir {

std::string_view type_name(Type t) {
    switch (t) {
        case Type::Integer: return "int";
        case Type::Double: return "dbl";
        case Type::String: return "str";
        case Type::Bool: return "bool";
    }
    return "?";
}

std::string_view runtime_fn_name(RuntimeFn fn) {
    switch (fn) {
        case RuntimeFn::PrintString: return "print_string";
        case RuntimeFn::PrintInteger: return "print_integer";
        case RuntimeFn::PrintDouble: return "print_double";
        case RuntimeFn::PrintZone: return "print_zone";
        case RuntimeFn::PrintNewline: return "print_newline";
        case RuntimeFn::CInt: return "cint";
        case RuntimeFn::IntDiv: return "intdiv";
        case RuntimeFn::StrCmp: return "strcmp";
    }
    return "?";
}

std::string_view op_name(Op op) {
    switch (op) {
        case Op::Assign: return "assign";
        case Op::Add: return "add";
        case Op::Sub: return "sub";
        case Op::Mul: return "mul";
        case Op::Div: return "div";
        case Op::Pow: return "pow";
        case Op::Mod: return "mod";
        case Op::Concat: return "concat";
        case Op::Neg: return "neg";
        case Op::BitAnd: return "and";
        case Op::BitOr: return "or";
        case Op::BitXor: return "xor";
        case Op::BitNot: return "not";
        case Op::CmpEq: return "eq";
        case Op::CmpNe: return "ne";
        case Op::CmpLt: return "lt";
        case Op::CmpLe: return "le";
        case Op::CmpGt: return "gt";
        case Op::CmpGe: return "ge";
        case Op::BoolToInt: return "bool2int";
        case Op::ToDouble: return "todouble";
        case Op::Call: return "call";
        case Op::Jump: return "jump";
        case Op::JumpIfFalse: return "jumpif.false";
        case Op::JumpIfTrue: return "jumpif.true";
        case Op::Label: return "label";
        case Op::End: return "end";
    }
    return "?";
}

namespace {

std::string value_str(const Function& fn, const Value& v) {
    switch (v.kind) {
        case Value::Kind::None: return "_";
        case Value::Kind::Var: return std::format("{}:{}", fn.vars[v.index].name, type_name(v.type));
        case Value::Kind::Temp: return std::format("t{}:{}", v.index, type_name(v.type));
        case Value::Kind::Int: return std::to_string(v.int_value);
        case Value::Kind::Double: return std::format("{}d", v.double_value);
        case Value::Kind::String: return std::format("\"{}\"", v.string_value);
    }
    return "?";
}

}  // namespace

std::string print(const Module& module) {
    const Function& fn = module.main;
    std::string out;
    out += "vars:";
    for (const auto& v : fn.vars) out += std::format(" {}:{}", v.name, type_name(v.type));
    out += std::format("\ntemps: {}\n", fn.temp_count);
    for (const auto& in : fn.code) {
        if (in.op == Op::Label) {
            out += std::format("L{}:\n", in.label);
            continue;
        }
        std::string line = "  ";
        if (!in.result.is_none()) line += value_str(fn, in.result) + " = ";
        line += op_name(in.op);
        if (in.op == Op::Call) {
            line += std::format(" {}(", runtime_fn_name(in.fn));
            for (std::size_t i = 0; i < in.args.size(); ++i) {
                if (i) line += ", ";
                line += value_str(fn, in.args[i]);
            }
            line += ')';
        }
        if (!in.a.is_none()) line += " " + value_str(fn, in.a);
        if (!in.b.is_none()) line += ", " + value_str(fn, in.b);
        if (in.op == Op::Jump || in.op == Op::JumpIfFalse || in.op == Op::JumpIfTrue) {
            line += std::format(" -> L{}", in.label);
        }
        out += line + '\n';
    }
    return out;
}

}  // namespace pasic::ir
