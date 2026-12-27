// IR -> Zend opcodes (DESIGN.md section 3.4), targeting PHP 8.4.
//
// The op_array is built the way zend_compile() builds one for a PHP file:
// operands use the pre-pass_two encoding (temporary numbers, literal
// indexes, absolute jump targets), and pass_two() then relocates operands,
// installs VM handlers, and computes live ranges.
//
// TODO(compat): opcode-level details are PHP-version specific; this file is
// the compatibility layer to split when supporting more than PHP 8.4.

#include "zend/zend_backend.hpp"

#include <cstring>
#include <format>
#include <string>
#include <vector>

#include "common/diagnostic.hpp"
#include "ir/pipeline.hpp"

#if PHP_VERSION_ID < 80400 || PHP_VERSION_ID >= 80500
#error "the PASIC Zend backend currently supports PHP 8.4 only"
#endif

namespace pasic::zend_backend {

using ir::Instr;
using ir::Op;
using ir::Value;

std::string_view runtime_function_name(ir::RuntimeFn fn) {
    switch (fn) {
        case ir::RuntimeFn::PrintString: return "pasic\\runtime\\print_string";
        case ir::RuntimeFn::PrintInteger: return "pasic\\runtime\\print_integer";
        case ir::RuntimeFn::PrintDouble: return "pasic\\runtime\\print_double";
        case ir::RuntimeFn::PrintZone: return "pasic\\runtime\\print_zone";
        case ir::RuntimeFn::PrintNewline: return "pasic\\runtime\\print_newline";
        case ir::RuntimeFn::CInt: return "pasic\\runtime\\cint";
        case ir::RuntimeFn::IntDiv: return "intdiv";  // PHP built-ins with matching semantics
        case ir::RuntimeFn::StrCmp: return "strcmp";
    }
    return "";
}

namespace {

class Emitter {
public:
    Emitter(zend_op_array* op_array, const ir::Function& fn) : op_(op_array), fn_(fn) {
        temp_kind_.assign(fn.temp_count, IS_TMP_VAR);
        next_temp_ = fn.temp_count;
        label_pos_.assign(fn.label_count, UINT32_MAX);
    }

    // Returns an error message for internal inconsistencies.
    std::string run() {
        declare_variables();
        initialize_variables();
        for (const Instr& in : fn_.code) {
            std::string err = instr(in);
            if (!err.empty()) return err;
        }
        for (const auto& [opline, label] : fixups_) {
            if (label_pos_[label] == UINT32_MAX) return std::format("unplaced label L{}", label);
            zend_op* o = &op_->opcodes[opline];
            if (o->opcode == ZEND_JMP) {
                o->op1.opline_num = label_pos_[label];
            } else {
                o->op2.opline_num = label_pos_[label];
            }
        }
        op_->T = next_temp_;
        return {};
    }

    std::uint32_t capacity() const { return capacity_; }

private:
    zend_op* new_op(std::uint8_t opcode, SourceLocation loc) {
        if (op_->last >= capacity_) {
            capacity_ = capacity_ ? capacity_ * 2 : 64;
            op_->opcodes = static_cast<zend_op*>(erealloc(op_->opcodes, capacity_ * sizeof(zend_op)));
        }
        zend_op* o = &op_->opcodes[op_->last++];
        std::memset(o, 0, sizeof *o);  // all operand types IS_UNUSED
        o->opcode = opcode;
        o->lineno = loc.line ? loc.line : 1;
        return o;
    }

    std::uint32_t add_literal(zval* zv) {
        op_->literals = static_cast<zval*>(erealloc(op_->literals, (op_->last_literal + 1) * sizeof(zval)));
        zval* lit = &op_->literals[op_->last_literal];
        ZVAL_COPY_VALUE(lit, zv);
        Z_EXTRA_P(lit) = 0;
        return op_->last_literal++;
    }

    std::uint32_t string_literal(std::string_view s) {
        zval zv;
        ZVAL_STR(&zv, zend_new_interned_string(zend_string_init(s.data(), s.size(), 0)));
        return add_literal(&zv);
    }

    void set_operand(znode_op& node, std::uint8_t& type, const Value& v) {
        zval zv;
        switch (v.kind) {
            case Value::Kind::Var:
                type = IS_CV;
                node.var = EX_NUM_TO_VAR(v.index);
                return;
            case Value::Kind::Temp:
                type = temp_kind_[v.index];
                node.var = v.index;
                return;
            case Value::Kind::Int:
                ZVAL_LONG(&zv, v.int_value);
                break;
            case Value::Kind::Double:
                ZVAL_DOUBLE(&zv, v.double_value);
                break;
            case Value::Kind::String:
                type = IS_CONST;
                node.constant = string_literal(v.string_value);
                return;
            case Value::Kind::None:
                type = IS_UNUSED;
                return;
        }
        type = IS_CONST;
        node.constant = add_literal(&zv);
    }

    void set_result(zend_op* o, const Value& v, std::uint8_t kind = IS_TMP_VAR) {
        temp_kind_[v.index] = kind;
        o->result_type = kind;
        o->result.var = v.index;
    }

    // Loads a constant into a fresh TMP, for opcodes without CONST handlers.
    Value materialize(const Value& v, SourceLocation loc) {
        std::uint32_t t = next_temp_++;
        temp_kind_.push_back(IS_TMP_VAR);
        zend_op* o = new_op(ZEND_QM_ASSIGN, loc);
        set_operand(o->op1, o->op1_type, v);
        o->result_type = IS_TMP_VAR;
        o->result.var = t;
        return Value::temp(t, v.type);
    }

    void binary(std::uint8_t opcode, const Instr& in, const Value& a, const Value& b) {
        Value lhs = a;
        if (a.is_constant() && b.is_constant()) lhs = materialize(a, in.loc);
        zend_op* o = new_op(opcode, in.loc);
        set_operand(o->op1, o->op1_type, lhs);
        set_operand(o->op2, o->op2_type, b);
        set_result(o, in.result);
    }

    void declare_variables() {
        op_->last_var = static_cast<int>(fn_.vars.size());
        if (fn_.vars.empty()) return;
        op_->vars = static_cast<zend_string**>(emalloc(fn_.vars.size() * sizeof(zend_string*)));
        for (std::size_t i = 0; i < fn_.vars.size(); ++i) {
            const std::string& name = fn_.vars[i].name;
            op_->vars[i] = zend_new_interned_string(zend_string_init(name.data(), name.size(), 0));
        }
    }

    // QuickBASIC variables start as 0 or "", never undefined.
    void initialize_variables() {
        for (std::uint32_t i = 0; i < fn_.vars.size(); ++i) {
            const ir::Variable& var = fn_.vars[i];
            if (var.hidden) continue;
            Value init = var.type == ir::Type::String    ? Value::of_string("")
                         : var.type == ir::Type::Integer ? Value::of_int(0)
                                                         : Value::of_double(0.0);
            zend_op* o = new_op(ZEND_ASSIGN, {1, 1});
            set_operand(o->op1, o->op1_type, Value::var(i, var.type));
            set_operand(o->op2, o->op2_type, init);
        }
    }

    std::string call(const Instr& in) {
        std::string_view name = runtime_function_name(in.fn);
        zend_string* lcname = zend_new_interned_string(zend_string_init(name.data(), name.size(), 0));
        auto* fbc = static_cast<zend_function*>(zend_hash_find_ptr(CG(function_table), lcname));
        if (!fbc) return std::format("runtime function {} is not available", name);
        auto argc = static_cast<std::uint32_t>(in.args.size());

        zend_op* init = new_op(ZEND_INIT_FCALL, in.loc);
        init->extended_value = argc;
        init->op1.num = zend_vm_calc_used_stack(argc, fbc);
        init->op2_type = IS_CONST;
        zval zv;
        ZVAL_STR(&zv, lcname);
        init->op2.constant = add_literal(&zv);
        init->result.num = op_->cache_size;
        op_->cache_size += sizeof(void*);
        zend_op init_copy = *init;  // new_op may reallocate the opcode array

        for (std::uint32_t i = 0; i < argc; ++i) {
            const Value& arg = in.args[i];
            bool by_var = arg.kind == Value::Kind::Var ||
                          (arg.kind == Value::Kind::Temp && temp_kind_[arg.index] == IS_VAR);
            zend_op* send = new_op(by_var ? ZEND_SEND_VAR : ZEND_SEND_VAL, in.loc);
            set_operand(send->op1, send->op1_type, arg);
            send->op2.opline_num = i + 1;
            send->result.var = EX_NUM_TO_VAR(i);
        }

        zend_op* do_call = new_op(zend_get_call_op(&init_copy, fbc), in.loc);
        if (!in.result.is_none()) set_result(do_call, in.result, IS_VAR);
        return {};
    }

    void jump(const Instr& in, std::uint8_t opcode) {
        zend_op* o = new_op(opcode, in.loc);
        if (opcode != ZEND_JMP) set_operand(o->op1, o->op1_type, in.a);
        fixups_.emplace_back(op_->last - 1, in.label);
    }

    std::string instr(const Instr& in) {
        switch (in.op) {
            case Op::Label:
                label_pos_[in.label] = op_->last;
                return {};
            case Op::Assign: {
                zend_op* o = new_op(ZEND_ASSIGN, in.loc);
                set_operand(o->op1, o->op1_type, in.result);
                set_operand(o->op2, o->op2_type, in.a);
                return {};
            }
            case Op::Add: binary(ZEND_ADD, in, in.a, in.b); return {};
            case Op::Sub: binary(ZEND_SUB, in, in.a, in.b); return {};
            case Op::Mul: binary(ZEND_MUL, in, in.a, in.b); return {};
            case Op::Div: binary(ZEND_DIV, in, in.a, in.b); return {};
            case Op::Pow: binary(ZEND_POW, in, in.a, in.b); return {};
            case Op::Mod: binary(ZEND_MOD, in, in.a, in.b); return {};
            case Op::Concat: binary(ZEND_CONCAT, in, in.a, in.b); return {};
            case Op::BitAnd: binary(ZEND_BW_AND, in, in.a, in.b); return {};
            case Op::BitOr: binary(ZEND_BW_OR, in, in.a, in.b); return {};
            case Op::BitXor: binary(ZEND_BW_XOR, in, in.a, in.b); return {};
            case Op::CmpEq: binary(ZEND_IS_EQUAL, in, in.a, in.b); return {};
            case Op::CmpNe: binary(ZEND_IS_NOT_EQUAL, in, in.a, in.b); return {};
            case Op::CmpLt: binary(ZEND_IS_SMALLER, in, in.a, in.b); return {};
            case Op::CmpLe: binary(ZEND_IS_SMALLER_OR_EQUAL, in, in.a, in.b); return {};
            case Op::CmpGt: binary(ZEND_IS_SMALLER, in, in.b, in.a); return {};
            case Op::CmpGe: binary(ZEND_IS_SMALLER_OR_EQUAL, in, in.b, in.a); return {};
            case Op::Neg: binary(ZEND_MUL, in, in.a, in.a.type == ir::Type::Double ? Value::of_double(-1.0) : Value::of_int(-1)); return {};
            case Op::BoolToInt:  // 0 - true == -1
                binary(ZEND_SUB, in, Value::of_int(0), in.a);
                return {};
            case Op::BitNot: {
                Value a = in.a.is_constant() ? materialize(in.a, in.loc) : in.a;
                zend_op* o = new_op(ZEND_BW_NOT, in.loc);
                set_operand(o->op1, o->op1_type, a);
                set_result(o, in.result);
                return {};
            }
            case Op::ToDouble: {
                zend_op* o = new_op(ZEND_CAST, in.loc);
                set_operand(o->op1, o->op1_type, in.a);
                o->extended_value = IS_DOUBLE;
                set_result(o, in.result);
                return {};
            }
            case Op::Call:
                return call(in);
            case Op::Jump:
                jump(in, ZEND_JMP);
                return {};
            case Op::JumpIfFalse:
            case Op::JumpIfTrue: {
                bool on_true = in.op == Op::JumpIfTrue;
                if (in.a.is_constant()) {  // JMPZ/JMPNZ have no CONST handlers
                    bool truthy = in.a.kind == Value::Kind::Int ? in.a.int_value != 0 : in.a.double_value != 0.0;
                    if (truthy == on_true) jump(in, ZEND_JMP);
                    return {};
                }
                jump(in, on_true ? ZEND_JMPNZ : ZEND_JMPZ);
                return {};
            }
            case Op::End: {
                zend_op* o = new_op(ZEND_RETURN, in.loc);
                set_operand(o->op1, o->op1_type, Value::of_int(1));
                o->extended_value = static_cast<std::uint32_t>(-1);
                return {};
            }
        }
        return std::format("unsupported IR operation {}", ir::op_name(in.op));
    }

    zend_op_array* op_;
    const ir::Function& fn_;
    std::vector<std::uint8_t> temp_kind_;
    std::uint32_t next_temp_ = 0;
    std::vector<std::uint32_t> label_pos_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> fixups_;
    std::uint32_t capacity_ = 0;
};

// Throws ParseError for the diagnostics. While CG(in_compilation) is set,
// the exception takes its file and line from the compiler globals.
void throw_compile_errors(const std::vector<Diagnostic>& diags, zend_string* path) {
    // PHP adds " in <file> on line <n>" for the first error; further errors
    // are listed with their positions.
    std::string message = diags.front().message;
    if (diags.size() > 1) {
        message += std::format(" (and {} more)", diags.size() - 1);
        for (std::size_t i = 1; i < diags.size(); ++i) {
            message += std::format("\n  line {}:{}: {}", diags[i].loc.line, diags[i].loc.column, diags[i].message);
        }
        message += "\n ";
    }
    CG(zend_lineno) = diags.front().loc.line;
    zend_throw_exception(zend_ce_parse_error, message.c_str(), 0);
}

}  // namespace

zend_op_array* compile(std::string_view source, zend_string* path) {
    zend_string* original_filename = CG(compiled_filename);
    bool original_in_compilation = CG(in_compilation);
    zend_set_compiled_filename(path);
    CG(in_compilation) = 1;

    zend_op_array* result = nullptr;
    auto module = compile_to_ir(source);
    if (!module) {
        throw_compile_errors(module.error(), path);
    } else {
        zend_op_array* op_array = static_cast<zend_op_array*>(emalloc(sizeof(zend_op_array)));
        init_op_array(op_array, ZEND_USER_FUNCTION, 64);
        op_array->fn_flags |= ZEND_ACC_HEAP_RT_CACHE;
        zend_op_array* original_active = CG(active_op_array);
        CG(active_op_array) = op_array;

        Emitter emitter(op_array, module->main);
        std::string err = emitter.run();
        op_array->line_start = 1;
        op_array->line_end = op_array->last ? op_array->opcodes[op_array->last - 1].lineno : 1;

        if (err.empty()) {
            // pass_two() sizes its reallocations from CG(context), which
            // belongs to whatever PHP compilation (if any) is in progress.
            zend_oparray_context saved_context = CG(context);
            std::memset(&CG(context), 0, sizeof(CG(context)));
            CG(context).vars_size = op_array->last_var;
            CG(context).opcodes_size = static_cast<int>(emitter.capacity());
            CG(context).literals_size = op_array->last_literal;
            pass_two(op_array);
            CG(context) = saved_context;
            result = op_array;
        } else {
            destroy_op_array(op_array);
            efree(op_array);
            throw_compile_errors({Diagnostic{{1, 1}, "internal compiler error: " + err}}, path);
        }
        CG(active_op_array) = original_active;
    }

    CG(in_compilation) = original_in_compilation;
    zend_restore_compiled_filename(original_filename);
    return result;
}

}  // namespace pasic::zend_backend
