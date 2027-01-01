module;

#include "ir/runtime_functions.hpp"


module pasic.ir;

import std;

import :ir;

namespace pasic::ir {

std::string_view type_name(Type t) {
    switch (t) {
        case Type::Integer: return "int";
        case Type::Double: return "dbl";
        case Type::String: return "str";
        case Type::Bool: return "bool";
        case Type::Array: return "arr";
        case Type::Record: return "rec";
        case Type::Opaque: return "php";
    }
    return "?";
}

std::string_view runtime_fn_name(RuntimeFn fn) {
    switch (fn) {
#define PASIC_X(id, name) \
    case RuntimeFn::id: return name;
        PASIC_RUNTIME_FUNCTIONS(PASIC_X)
#undef PASIC_X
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
        case Op::IntDiv: return "intdiv";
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
        case Op::PhpToString: return "phpstring";
        case Op::Load: return "load";
        case Op::Store: return "store";
        case Op::Call: return "call";
        case Op::CallUser: return "calluser";
        case Op::CallPhp: return "callphp";
        case Op::CallMethod: return "callmethod";
        case Op::CallNew: return "callnew";
        case Op::ItemGet: return "item.get";
        case Op::ItemHas: return "item.has";
        case Op::ItemSet: return "item.set";
        case Op::ItemRemove: return "item.remove";
        case Op::ArrayNew: return "array.new";
        case Op::IterBegin: return "iter.begin";
        case Op::IterFetch: return "iter.fetch";
        case Op::IterEnd: return "iter.end";
        case Op::Return: return "return";
        case Op::Jump: return "jump";
        case Op::JumpIfFalse: return "jumpif.false";
        case Op::JumpIfTrue: return "jumpif.true";
        case Op::Switch: return "switch";
        case Op::Gosub: return "gosub";
        case Op::GosubReturn: return "gosub.return";
        case Op::GosubDrop: return "gosub.drop";
        case Op::ResumeAt: return "resume.at";
        case Op::GlobalTrap: return "trap.global";
        case Op::Rethrow: return "rethrow";
        case Op::StmtMark: return "stmt";
        case Op::Label: return "label";
        case Op::End: return "end";
    }
    return "?";
}

namespace {

std::string escape(std::string_view s) {
    std::string out;
    for (unsigned char c : s) {
        if (c < 0x20 || c >= 0x7f || c == '"' || c == '\\') {
            out += std::format("\\x{:02X}", c);
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::string value_str(const Function& fn, const Value& v) {
    switch (v.kind) {
        case Value::Kind::None: return "_";
        case Value::Kind::Var: return std::format("{}:{}", fn.vars[v.index].name, type_name(v.type));
        case Value::Kind::Temp: return std::format("t{}:{}", v.index, type_name(v.type));
        case Value::Kind::Int: return std::to_string(v.int_value);
        case Value::Kind::Double: return std::format("{}d", v.double_value);
        case Value::Kind::String: return std::format("\"{}\"", escape(v.string_value));
        case Value::Kind::Null: return "null";
    }
    return "?";
}

std::string place_str(const Function& fn, const Place& p) {
    std::string out = value_str(fn, p.base);
    for (const auto& k : p.path) out += "[" + value_str(fn, k) + "]";
    return out;
}

void print_function(std::string& out, const Module& module, const Function& fn) {
    static constexpr std::string_view kinds[] = {"MAIN", "SUB", "FUNCTION", "HANDLER"};
    out += std::format("{} {}", kinds[static_cast<int>(fn.kind)], fn.name.empty() ? "<main>" : fn.name);
    if (fn.traps_errors) out += " [traps errors]";
    out += "\nvars:";
    for (std::size_t i = 0; i < fn.vars.size(); ++i) {
        const auto& v = fn.vars[i];
        out += std::format(" {}:{}", v.name, type_name(v.type));
        if (v.type == Type::Array) out += std::format("<{}>", type_name(v.element));
        if (i < fn.params.size()) out += fn.params[i] ? "(param&)" : "(param)";
        if (v.global) out += "(global)";
        if (v.is_static) out += "(static)";
    }
    out += std::format("\ntemps: {}\n", fn.temp_count);
    for (const auto& in : fn.code) {
        if (in.op == Op::Label) {
            out += std::format("L{}:\n", in.label);
            continue;
        }
        std::string line = "  ";
        if (!in.result.is_none()) line += value_str(fn, in.result) + " = ";
        line += op_name(in.op);
        bool php_object = in.op == Op::CallMethod || in.op == Op::CallNew;
        if (in.op == Op::Call || in.op == Op::CallUser || in.op == Op::CallPhp || php_object) {
            line += in.op == Op::Call       ? std::format(" {}(", runtime_fn_name(in.fn))
                    : in.op == Op::CallUser ? std::format(" {}(", module.procedures[in.callee].name)
                    : in.op == Op::CallPhp  ? std::format(" \\{}(", in.a.string_value)
                    : in.op == Op::CallNew  ? std::format(" {}(", value_str(fn, in.a))
                                            : std::format(" {}{}, {}(", in.a.type == Type::String ? "static " : "",
                                                          value_str(fn, in.a), value_str(fn, in.b));
            for (std::size_t i = 0; i < in.args.size(); ++i) {
                if (i) line += ", ";
                line += in.args[i].ref ? "&" + place_str(fn, *in.args[i].ref) : value_str(fn, in.args[i].value);
            }
            line += ')';
        }
        bool item = in.op == Op::ItemGet || in.op == Op::ItemHas || in.op == Op::ItemSet || in.op == Op::ItemRemove;
        if (item) {
            line += " " + (in.op == Op::ItemSet || in.op == Op::ItemRemove ? place_str(fn, in.place) : value_str(fn, in.a)) + " ";
            for (const auto& k : in.args) line += "[" + (k.value.is_none() ? std::string() : value_str(fn, k.value)) + "]";
            if (in.op == Op::ItemSet) line += ", " + value_str(fn, in.a);
        } else if (in.op == Op::ArrayNew) {
            line += " [";
            for (std::size_t i = 0; i + 1 < in.args.size(); i += 2) {
                if (i) line += ", ";
                if (!in.args[i].value.is_none()) line += value_str(fn, in.args[i].value) + " => ";
                line += value_str(fn, in.args[i + 1].value);
            }
            line += ']';
        }
        if (in.op == Op::Load || in.op == Op::Store) line += " " + place_str(fn, in.place);
        if (!in.a.is_none() && in.op != Op::CallPhp && !php_object && !item) line += (in.op == Op::Store ? ", " : " ") + value_str(fn, in.a);
        if (!in.b.is_none() && !php_object) line += ", " + value_str(fn, in.b);
        if (in.op == Op::Switch) {
            for (const auto& [v, l] : in.cases) line += std::format(" {}->L{}", v, l);
            line += std::format(" else->L{}", in.label);
        }
        if (in.op == Op::Jump || in.op == Op::JumpIfFalse || in.op == Op::JumpIfTrue || in.op == Op::Gosub ||
            in.op == Op::IterBegin || in.op == Op::IterFetch) {
            line += std::format(" -> L{}", in.label);
        }
        out += line + '\n';
    }
    if (!fn.gosub_returns.empty()) {
        out += "gosub returns:";
        for (std::size_t i = 0; i < fn.gosub_returns.size(); ++i) out += std::format(" {}->L{}", i, fn.gosub_returns[i]);
        out += '\n';
    }
    if (!fn.resume_points.empty()) {
        out += "resume points:";
        for (std::size_t i = 0; i < fn.resume_points.size(); ++i) {
            out += std::format(" {}:L{}/L{}", i, fn.resume_points[i].start, fn.resume_points[i].next);
        }
        out += '\n';
    }
    if (!fn.resume_labels.empty()) {
        out += "resume labels:";
        for (std::size_t i = 0; i < fn.resume_labels.size(); ++i) out += std::format(" {}->L{}", i + 2, fn.resume_labels[i]);
        out += '\n';
    }
}

}  // namespace

std::string print(const Module& module) {
    std::string out;
    print_function(out, module, module.main);
    for (const auto& p : module.procedures) {
        out += '\n';
        print_function(out, module, p);
    }
    if (module.handler) {
        out += '\n';
        print_function(out, module, *module.handler);
    }
    if (!module.data.empty()) {
        out += "\ndata:";
        std::size_t i = 0;
        while (i < module.data.size()) {
            std::size_t end = module.data.find('\0', i);
            out += std::format(" {}\"{}\"", module.data[i] == 'S' ? "" : "u", escape(module.data.substr(i + 1, end - i - 1)));
            i = end + 1;
        }
        out += '\n';
    }
    return out;
}

}  // namespace pasic::ir
