// IR -> Zend opcodes (DESIGN.md section 3.4), targeting PHP 8.4.
//
// Op arrays are built the way zend_compile() builds them: operands use the
// pre-pass_two encoding (temporary numbers, literal indexes, absolute jump
// targets), and pass_two() then relocates operands, installs VM handlers,
// and computes live ranges.
//
// Mapping:
//  - module-level code -> the file's op_array; SUBs, FUNCTIONs, and the
//    ON ERROR handler -> user functions "pasic\p<hash>\<name>" in the
//    function table, called with INIT_FCALL_BY_NAME, all arguments by
//    reference;
//  - module-level variables -> PHP globals bound with BIND_GLOBAL;
//  - arrays and records -> PHP arrays, element access with FETCH_DIM_*;
//  - GOSUB -> a return-site stack in a hidden local array, RETURN pops it
//    and dispatches with SWITCH_LONG;
//  - ON ERROR -> functions that trap errors run inside try/catch; the catch
//    block asks the runtime (error_trap) to run the handler and resumes at
//    the failing statement (or the next) through SWITCH_LONG on a statement
//    marker variable.
//
// TODO(compat): opcode-level details are PHP-version specific; this file is
// the compatibility layer to split when supporting more than PHP 8.4.


#include "zend/zend_backend.hpp"

import std;

import pasic.common;
import pasic.ir;

#if PHP_VERSION_ID < 80400 || PHP_VERSION_ID >= 80500
#error "the PASIC Zend backend currently supports PHP 8.4 only"
#endif

namespace pasic::zend_backend {

using ir::Instr;
using ir::Op;
using ir::Value;

std::string runtime_function_name(ir::RuntimeFn fn) {
    switch (fn) {
        // PHP built-ins with matching semantics
        case ir::RuntimeFn::StrCmp: return "strcmp";
        default: return "pasic\\runtime\\" + std::string(ir::runtime_fn_name(fn));
    }
}

namespace {

zend_string* intern(std::string_view s) { return zend_new_interned_string(zend_string_init(s.data(), s.size(), 0)); }

// A PASIC name as a PHP identifier: lower case, without the type suffix
// and the "()" of array names. TWICE% -> twice, VALUES#() -> values.
std::string php_identifier(std::string_view name) {
    if (name.ends_with("()")) name.remove_suffix(2);
    if (!name.empty() && std::string_view("%&!#$@").find(name.back()) != std::string_view::npos) name.remove_suffix(1);
    std::string out(name);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The PHP type of a FUNCTION result of type `t` (and the type a parameter
// is converted to on entry), as a type mask; 0 for none (arrays, records,
// '@').
std::uint32_t php_type_mask(ir::Type t) {
    switch (t) {
        case ir::Type::Integer: return MAY_BE_LONG;
        case ir::Type::Double: return MAY_BE_DOUBLE;
        case ir::Type::String: return MAY_BE_STRING;
        default: return 0;
    }
}

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return r;
}

struct Names {
    std::vector<std::string> procedures;  // lower-case function names
    std::string handler;
};

// The PHP global holding STATIC variable `var` of the procedure whose
// function is `function_name`; not a valid PASIC name, so programs and
// PHP code using PASIC names cannot collide with it.
std::string static_global_name(std::string_view function_name, std::string_view var) {
    return std::format("{}\\{}", function_name, var);
}

class Emitter {
public:
    Emitter(zend_op_array* op_array, const ir::Function& fn, const ir::Module& module, const Names& names)
        : op_(op_array), fn_(fn), module_(module), names_(names) {
        temp_kind_.assign(fn.temp_count, IS_TMP_VAR);
        next_temp_ = fn.temp_count;
        label_pos_.assign(fn.label_count, UINT32_MAX);
        next_label_ = fn.label_count;
        for (std::uint32_t i = 0; i < fn.vars.size(); ++i) cv_names_.push_back(fn.vars[i].name);
    }

    // Extra globals main must initialize (used only by procedures).
    void set_extra_globals(std::vector<ir::Variable> extra) { extra_globals_ = std::move(extra); }
    // Name prefix of this procedure's STATIC variables (its function name).
    void set_static_prefix(std::string prefix) { static_prefix_ = std::move(prefix); }

    // Returns an error message for internal inconsistencies.
    std::string run() {
        bool is_main = fn_.kind == ir::Function::Kind::Main;
        // Parameters
        for (std::uint32_t i = 0; i < fn_.params.size(); ++i) {
            zend_op* o = new_op(ZEND_RECV, fn_.loc);
            o->result_type = IS_CV;
            o->result.var = EX_NUM_TO_VAR(i);
            o->op1.num = i + 1;
            o->op2.num = MAY_BE_ANY;
        }
        // PHP code may pass any value (the parameters have no PHP types, see
        // new_function): a typed parameter of another type is converted
        // as a PHP value is (error 13 if it cannot be), in place, so a
        // variable passed by reference keeps the converted value. PASIC
        // callers pass the right types, so this is one TYPE_CHECK each.
        for (std::uint32_t i = 0; i < fn_.params.size(); ++i) {
            std::uint32_t mask = php_type_mask(fn_.vars[i].type);
            if (!mask) continue;
            Value param = Value::var(i, fn_.vars[i].type);
            Value ok = fresh_temp(IS_TMP_VAR, ir::Type::Bool);
            zend_op* check = new_op(ZEND_TYPE_CHECK, fn_.loc);
            set_operand(check->op1, check->op1_type, param);
            check->extended_value = mask;
            set_result(check, ok, IS_TMP_VAR);
            zend_op* skip = new_op(ZEND_JMPNZ, fn_.loc);
            set_operand(skip->op1, skip->op1_type, ok);
            std::uint32_t skip_at = op_->last - 1;
            std::int64_t kind = mask == MAY_BE_LONG ? 0 : mask == MAY_BE_DOUBLE ? 1 : 2;  // php_kind()
            Value converted = fresh_temp(IS_VAR, fn_.vars[i].type);
            std::string err = call_known(runtime_function_name(ir::RuntimeFn::FromPhp),
                                         {ir::Arg{param}, ir::Arg{Value::of_int(kind)}}, converted, fn_.loc);
            if (!err.empty()) return err;
            assign_cv(i, converted, fn_.loc);
            op_->opcodes[skip_at].op2.opline_num = op_->last;
        }
        std::uint32_t extra_base = static_cast<std::uint32_t>(cv_names_.size());
        for (const auto& v : extra_globals_) cv_names_.push_back(v.name);
        // Globals
        for (std::uint32_t i = 0; i < cv_names_.size(); ++i) {
            bool is_static = i < fn_.vars.size() && fn_.vars[i].is_static;
            bool global = i < fn_.vars.size() ? fn_.vars[i].global || is_static : true;
            if (!global) continue;
            zend_op* o = new_op(ZEND_BIND_GLOBAL, fn_.loc);
            o->op1_type = IS_CV;
            o->op1.var = EX_NUM_TO_VAR(i);
            o->op2_type = IS_CONST;
            o->op2.constant = string_literal(is_static ? static_global_name(static_prefix_, cv_names_[i]) : cv_names_[i]);
            o->extended_value = cache_slot();
        }
        // Initial values (QuickBASIC variables start as 0 or "").
        for (std::uint32_t i = 0; i < fn_.vars.size(); ++i) {
            const ir::Variable& v = fn_.vars[i];
            if (v.hidden || i < fn_.params.size()) continue;
            if ((v.global || v.is_static) && !is_main) continue;
            if (fn_.kind == ir::Function::Kind::Handler) continue;
            initialize(i, v.type);
        }
        for (std::uint32_t k = 0; k < extra_globals_.size(); ++k) initialize(extra_base + k, extra_globals_[k].type);
        if (is_main) {
            call_named("pasic\\runtime\\program_init",
                       {Value::of_string(names_.handler), Value::of_string(module_.data)}, Value::none(), fn_.loc);
        }
        if (!fn_.gosub_returns.empty()) {
            gosub_var_ = add_cv(".gosub");
            zval empty;
            ZVAL_EMPTY_ARRAY(&empty);
            zend_op* o = new_op(ZEND_ASSIGN, fn_.loc);
            o->op1_type = IS_CV;
            o->op1.var = EX_NUM_TO_VAR(gosub_var_);
            o->op2_type = IS_CONST;
            o->op2.constant = add_literal(&empty);
        }
        std::uint32_t try_op = 0;
        if (fn_.traps_errors) {
            stmt_var_ = add_cv(".stmt");
            assign_cv(stmt_var_, Value::of_int(-1), fn_.loc);
            if (fn_.local_trap) {
                exc_var_ = add_cv(".exc");
                rethrow_label_ = new_label();
                global_label_ = new_label();
            }
            try_op = op_->last;
        }

        for (const Instr& in : fn_.code) {
            std::string err = instr(in);
            if (!err.empty()) return err;
        }
        if (fn_.traps_errors) emit_catch(try_op);

        for (const auto& [opline, label] : fixups_) {
            if (label_pos_[label] == UINT32_MAX) return std::format("unplaced label L{}", label);
            zend_op* o = &op_->opcodes[opline];
            if (o->opcode == ZEND_JMP) {
                o->op1.opline_num = label_pos_[label];
            } else if (o->opcode == ZEND_FE_FETCH_R) {
                o->extended_value = label_pos_[label];
            } else {
                o->op2.opline_num = label_pos_[label];
            }
        }
        for (const auto& sw : switches_) {
            zend_op* o = &op_->opcodes[sw.opline];
            zval* table = &op_->literals[o->op2.constant];
            for (const auto& [key, label] : sw.cases) {
                if (label_pos_[label] == UINT32_MAX) return std::format("unplaced label L{}", label);
                zval target;
                ZVAL_LONG(&target, label_pos_[label]);
                zend_hash_index_update(Z_ARRVAL_P(table), key, &target);
            }
            if (label_pos_[sw.default_label] == UINT32_MAX) return std::format("unplaced label L{}", sw.default_label);
            o->extended_value = label_pos_[sw.default_label];
        }
        declare_variables();
        op_->T = next_temp_;
        return {};
    }

    std::uint32_t capacity() const { return capacity_; }
    std::uint32_t end_line() const { return static_cast<std::uint32_t>(fn_.end_loc.line); }

private:
    struct SwitchFixup {
        std::uint32_t opline;
        std::vector<std::pair<std::int64_t, std::uint32_t>> cases;
        std::uint32_t default_label;
    };

    std::uint32_t add_cv(std::string name) {
        cv_names_.push_back(std::move(name));
        return static_cast<std::uint32_t>(cv_names_.size() - 1);
    }

    std::uint32_t new_label() {
        label_pos_.push_back(UINT32_MAX);
        return next_label_++;
    }

    void place(std::uint32_t label) { label_pos_[label] = op_->last; }

    std::uint32_t cache_slot(std::uint32_t count = 1) {
        std::uint32_t slot = op_->cache_size;
        op_->cache_size += count * sizeof(void*);
        return slot;
    }

    // A record field in a place's path: its PHP property name, a string
    // constant (array keys are integers). Records are objects
    // (designs/RECORDCLASSES.md), so fields use the FETCH_OBJ opcodes, with
    // the three cache slots PHP gives a property access.
    static bool is_property(const Value& step) { return step.kind == Value::Kind::String; }

    zend_op* fetch_op(std::uint8_t dim_opcode, std::uint8_t obj_opcode, const Value& container, const Value& step,
                      SourceLocation loc) {
        bool prop = is_property(step);
        zend_op* o = new_op(prop ? obj_opcode : dim_opcode, loc);
        set_operand(o->op1, o->op1_type, container);
        set_operand(o->op2, o->op2_type, step);
        if (prop) o->extended_value = cache_slot(3);
        return o;
    }

    zend_op* new_op(std::uint8_t opcode, SourceLocation loc) {
        if (op_->last >= capacity_) {
            capacity_ = capacity_ ? capacity_ * 2 : 64;
            op_->opcodes = static_cast<zend_op*>(erealloc(op_->opcodes, capacity_ * sizeof(zend_op)));
        }
        zend_op* o = &op_->opcodes[op_->last++];
        std::memset(o, 0, sizeof *o);  // all operand types IS_UNUSED
        o->opcode = opcode;
        o->lineno = loc.line ? loc.line : (fn_.loc.line ? fn_.loc.line : 1);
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
        ZVAL_STR(&zv, intern(s));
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
            case Value::Kind::Null:
                ZVAL_NULL(&zv);
                break;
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

    Value fresh_temp(std::uint8_t kind, ir::Type type = ir::Type::Integer) {
        std::uint32_t t = next_temp_++;
        temp_kind_.push_back(kind);
        return Value::temp(t, type);
    }

    // Loads a constant into a fresh TMP, for opcodes without CONST handlers.
    Value materialize(const Value& v, SourceLocation loc) {
        Value t = fresh_temp(IS_TMP_VAR, v.type);
        zend_op* o = new_op(ZEND_QM_ASSIGN, loc);
        set_operand(o->op1, o->op1_type, v);
        o->result_type = IS_TMP_VAR;
        o->result.var = t.index;
        return t;
    }

    void initialize(std::uint32_t cv, ir::Type type) {
        Value init;
        switch (type) {
            case ir::Type::String: init = Value::of_string(""); break;
            case ir::Type::Integer: init = Value::of_int(0); break;
            case ir::Type::Double: init = Value::of_double(0.0); break;
            case ir::Type::Opaque: init = Value::null(); break;
            default: return;  // arrays and records: allocated by DIM code
        }
        assign_cv(cv, init, fn_.loc);
    }

    void assign_cv(std::uint32_t cv, const Value& v, SourceLocation loc) {
        zend_op* o = new_op(ZEND_ASSIGN, loc);
        o->op1_type = IS_CV;
        o->op1.var = EX_NUM_TO_VAR(cv);
        set_operand(o->op2, o->op2_type, v);
    }

    void binary(std::uint8_t opcode, const Instr& in, const Value& a, const Value& b) {
        Value lhs = a;
        if (a.is_constant() && b.is_constant()) lhs = materialize(a, in.loc);
        zend_op* o = new_op(opcode, in.loc);
        set_operand(o->op1, o->op1_type, lhs);
        set_operand(o->op2, o->op2_type, b);
        set_result(o, in.result);
    }

    // Integer + - * that overflows gives a PHP float; QuickBASIC raises
    // error 6. The result goes through a hidden CV (a TMP would be consumed
    // by the check):  cv = op a, b; if !is_long(cv) raise(6); result = cv.
    std::string checked(std::uint8_t opcode, const Instr& in, const Value& a, const Value& b) {
        if (in.result.type != ir::Type::Integer) {
            binary(opcode, in, a, b);
            return {};
        }
        if (overflow_var_ == UINT32_MAX) overflow_var_ = add_cv(".ovf");
        Value cv = Value::var(overflow_var_, ir::Type::Integer);
        Value raw = fresh_temp(IS_TMP_VAR);
        Instr op = in;
        op.result = raw;
        binary(opcode, op, a, b);
        zend_op* as = new_op(ZEND_ASSIGN, in.loc);
        set_operand(as->op1, as->op1_type, cv);
        set_operand(as->op2, as->op2_type, raw);
        Value is_long = fresh_temp(IS_TMP_VAR);
        zend_op* tc = new_op(ZEND_TYPE_CHECK, in.loc);
        set_operand(tc->op1, tc->op1_type, cv);
        tc->extended_value = MAY_BE_LONG;
        set_result(tc, is_long);
        std::uint32_t ok = new_label();
        zend_op* j = new_op(ZEND_JMPNZ, in.loc);
        set_operand(j->op1, j->op1_type, is_long);
        fixups_.emplace_back(op_->last - 1, ok);
        std::string err = call_known(runtime_function_name(ir::RuntimeFn::Raise), {ir::Arg{Value::of_int(6)}}, Value{}, in.loc);
        if (!err.empty()) return err;
        place(ok);
        zend_op* qm = new_op(ZEND_QM_ASSIGN, in.loc);
        set_operand(qm->op1, qm->op1_type, cv);
        set_result(qm, in.result);
        return {};
    }

    // An operand that is used more than once: a TMP is consumed by its first
    // use, so it is first assigned to the hidden CV `*cv` (created as `name`).
    Value reusable(const Value& v, std::uint32_t* cv, const char* name, SourceLocation loc) {
        if (v.kind != Value::Kind::Temp) return v;
        if (*cv == UINT32_MAX) *cv = add_cv(name);
        assign_cv(*cv, v, loc);
        return Value::var(*cv, v.type);
    }

    // `a \ b` inline, instead of calling intdiv(): PHP's DIV of two integers
    // gives an integer only when the division is exact, so
    //   result = (a - a % b) / b
    // A zero divisor reaches a DIV that throws PHP's DivisionByZeroError
    // (ERR 11), the message intdiv() gives too (MOD's would be "Modulo by
    // zero"). MIN \ -1 gives a float, which checked() turns into error 6.
    // A constant divisor needs neither check, except -1 (negation).
    std::string int_div(const Instr& in) {
        const Value& b = in.b;
        if (b.kind == Value::Kind::Int) {
            std::int64_t d = b.int_value;
            if (d == -1) return checked(ZEND_MUL, in, in.a, b);
            if (d == 0) {
                binary(ZEND_DIV, in, in.a, b);
                return {};
            }
            if (in.a.kind == Value::Kind::Int) {
                zend_op* o = new_op(ZEND_QM_ASSIGN, in.loc);
                set_operand(o->op1, o->op1_type, Value::of_int(in.a.int_value / d));
                set_result(o, in.result);
                return {};
            }
        }
        Value a = reusable(in.a, &div_a_var_, ".diva", in.loc);
        Value rb = b;
        bool variable = b.kind != Value::Kind::Int;
        if (variable) {
            rb = reusable(b, &div_b_var_, ".divb", in.loc);
            std::uint32_t nonzero = new_label();
            zend_op* j = new_op(ZEND_JMPNZ, in.loc);
            set_operand(j->op1, j->op1_type, rb);
            fixups_.emplace_back(op_->last - 1, nonzero);
            Value thrown = fresh_temp(IS_TMP_VAR);
            Instr zero = in;
            zero.result = thrown;
            binary(ZEND_DIV, zero, a, rb);
            zend_op* f = new_op(ZEND_FREE, in.loc);
            set_operand(f->op1, f->op1_type, thrown);
            place(nonzero);
        }
        Value rem = fresh_temp(IS_TMP_VAR);
        Instr mod = in;
        mod.result = rem;
        binary(ZEND_MOD, mod, a, rb);
        Value exact = fresh_temp(IS_TMP_VAR);
        Instr sub = in;
        sub.result = exact;
        binary(ZEND_SUB, sub, a, rem);
        if (variable) return checked(ZEND_DIV, in, exact, rb);
        binary(ZEND_DIV, in, exact, rb);
        return {};
    }

    // ---- PHP arrays (designs/PHPARRAYS.md)

    // Continues unless `v` has a type in `mask`, else raises error 13. A
    // TMP `v` is consumed; a CV is not.
    std::string type_guard(const Value& v, std::uint32_t mask, std::string_view why, SourceLocation loc) {
        Value matches = fresh_temp(IS_TMP_VAR);
        zend_op* tc = new_op(ZEND_TYPE_CHECK, loc);
        set_operand(tc->op1, tc->op1_type, v);
        tc->extended_value = mask;
        set_result(tc, matches);
        std::uint32_t ok = new_label();
        zend_op* j = new_op(ZEND_JMPNZ, loc);
        set_operand(j->op1, j->op1_type, matches);
        fixups_.emplace_back(op_->last - 1, ok);
        std::string err = call_known(runtime_function_name(ir::RuntimeFn::Raise),
                                     {ir::Arg{Value::of_int(13)}, ir::Arg{Value::of_string(std::string(why))}}, Value{}, loc);
        place(ok);
        return err;
    }

    static constexpr std::uint32_t kNotString = MAY_BE_ANY & ~MAY_BE_STRING;
    static constexpr std::uint32_t kWritable = MAY_BE_ARRAY | MAY_BE_OBJECT | MAY_BE_NULL;

    // The container of a write or removal must hold an array, an object, or
    // null: PHP would write into a string's characters, or fail on other
    // scalars with an Error. A place with a path is read once for the check
    // (its subscripts are in variables, see Lowerer::item_place); the TMP
    // is released by the check, so the write does not separate the array.
    std::string guard_writable(const ir::Place& place, SourceLocation loc) {
        Value v = place.path.empty() ? place.base : fetch_for_read(place, Value::none(), loc);
        return type_guard(v, kWritable, "an array element can only be written into an array, an object, or null", loc);
    }

    void dim_op(std::uint8_t opcode, const Value& container, const Value& key, const Value& result, std::uint8_t kind,
                SourceLocation loc) {
        zend_op* o = new_op(opcode, loc);
        set_operand(o->op1, o->op1_type, container);
        set_operand(o->op2, o->op2_type, key);  // none: UNUSED (append)
        if (!result.is_none()) set_result(o, result, kind);
    }

    // ITEM: FETCH_DIM_IS per key (no warning for a missing key; null goes on
    // as null). A string container is error 13 (PHP would index its
    // characters). A container that is a call result goes through the
    // hidden CV .item, which the check does not consume; it is released
    // right after the first fetch.
    std::string item_get(const Instr& in) {
        Value container = in.a;
        bool via_cv = container.kind == Value::Kind::Temp;
        if (via_cv) {
            if (item_var_ == UINT32_MAX) item_var_ = add_cv(".item");
            assign_cv(item_var_, container, in.loc);
            container = Value::var(item_var_, ir::Type::Opaque);
        }
        std::string err;
        if (!container.is_constant()) err = type_guard(container, kNotString, "a string is not an array", in.loc);
        Value cur = container;
        for (std::size_t i = 0; i < in.args.size(); ++i) {
            Value next = i + 1 == in.args.size() ? in.result : fresh_temp(IS_TMP_VAR, ir::Type::Opaque);
            dim_op(ZEND_FETCH_DIM_IS, cur, in.args[i].value, next, IS_TMP_VAR, in.loc);
            if (i == 0 && via_cv) {
                zend_op* u = new_op(ZEND_UNSET_CV, in.loc);
                u->op1_type = IS_CV;
                u->op1.var = EX_NUM_TO_VAR(item_var_);
            }
            cur = next;
        }
        return err;
    }

    // HASITEM%: isset() of the last level, FETCH_DIM_IS before it.
    std::string item_has(const Instr& in) {
        Value cur = in.a;
        for (std::size_t i = 0; i + 1 < in.args.size(); ++i) {
            Value next = fresh_temp(IS_TMP_VAR, ir::Type::Opaque);
            dim_op(ZEND_FETCH_DIM_IS, cur, in.args[i].value, next, IS_TMP_VAR, in.loc);
            cur = next;
        }
        zend_op* o = new_op(ZEND_ISSET_ISEMPTY_DIM_OBJ, in.loc);
        set_operand(o->op1, o->op1_type, cur);
        set_operand(o->op2, o->op2_type, in.args.back().value);
        o->extended_value = 0;  // isset, not empty
        set_result(o, in.result);
        return {};
    }

    // ITEM(...) = v and APPEND: FETCH_DIM_W through the levels (creating
    // missing ones, as PHP does), ASSIGN_DIM + OP_DATA on the last; an
    // UNUSED last key appends. REMOVE: FETCH_DIM_UNSET, UNSET_DIM.
    std::string item_write(const Instr& in) {
        bool remove = in.op == Op::ItemRemove;
        std::string err = guard_writable(in.place, in.loc);
        Value cur = fetch_for_write(in.place, in.place.path.size(), in.loc);
        for (std::size_t i = 0; i + 1 < in.args.size(); ++i) {
            Value next = fresh_temp(IS_VAR, ir::Type::Opaque);
            dim_op(remove ? ZEND_FETCH_DIM_UNSET : ZEND_FETCH_DIM_W, cur, in.args[i].value, next, IS_VAR, in.loc);
            cur = next;
        }
        dim_op(remove ? ZEND_UNSET_DIM : ZEND_ASSIGN_DIM, cur, in.args.back().value, Value::none(), IS_TMP_VAR, in.loc);
        if (!remove) {
            zend_op* data = new_op(ZEND_OP_DATA, in.loc);
            set_operand(data->op1, data->op1_type, in.a);
        }
        return err;
    }

    // ARRAY@ and MAP@: a literal when every key and value is a constant (as
    // PHP compiles [1, 2, 3]), else INIT_ARRAY + ADD_ARRAY_ELEMENT.
    std::string array_new(const Instr& in) {
        std::size_t count = in.args.size() / 2;
        bool constant = true, packed = true;
        for (std::size_t i = 0; i < in.args.size(); i += 2) {
            if (!in.args[i].value.is_none()) packed = false;
            if (!(in.args[i].value.is_none() || in.args[i].value.is_constant()) || !in.args[i + 1].value.is_constant()) {
                constant = false;
            }
        }
        if (constant) {
            zval arr;
            array_init_size(&arr, static_cast<std::uint32_t>(count));
            for (std::size_t i = 0; i < in.args.size(); i += 2) {
                zval v;
                const Value& value = in.args[i + 1].value;
                switch (value.kind) {
                    case Value::Kind::Int: ZVAL_LONG(&v, value.int_value); break;
                    case Value::Kind::Double: ZVAL_DOUBLE(&v, value.double_value); break;
                    case Value::Kind::String: ZVAL_STR(&v, intern(value.string_value)); break;
                    default: ZVAL_NULL(&v); break;
                }
                const Value& key = in.args[i].value;
                if (key.is_none()) {
                    zend_hash_next_index_insert(Z_ARRVAL(arr), &v);
                } else if (key.kind == Value::Kind::Int) {
                    zend_hash_index_update(Z_ARRVAL(arr), key.int_value, &v);
                } else if (key.kind == Value::Kind::String) {
                    // "5" is the key 5, as in PHP.
                    zend_symtable_update(Z_ARRVAL(arr), intern(key.string_value), &v);
                } else {  // null: the key ""
                    zend_hash_update(Z_ARRVAL(arr), ZSTR_EMPTY_ALLOC(), &v);
                }
            }
            zend_op* o = new_op(ZEND_QM_ASSIGN, in.loc);
            o->op1_type = IS_CONST;
            o->op1.constant = add_literal(&arr);
            set_result(o, in.result);
            return {};
        }
        for (std::size_t i = 0; i < in.args.size(); i += 2) {
            zend_op* o = new_op(i == 0 ? ZEND_INIT_ARRAY : ZEND_ADD_ARRAY_ELEMENT, in.loc);
            set_operand(o->op1, o->op1_type, in.args[i + 1].value);
            set_operand(o->op2, o->op2_type, in.args[i].value);
            if (i == 0) {
                o->extended_value = static_cast<std::uint32_t>(count << ZEND_ARRAY_SIZE_SHIFT);
                if (!packed) o->extended_value |= ZEND_ARRAY_NOT_PACKED;
            }
            set_result(o, in.result);
        }
        return {};
    }

    void declare_variables() {
        op_->last_var = static_cast<int>(cv_names_.size());
        if (cv_names_.empty()) return;
        op_->vars = static_cast<zend_string**>(emalloc(cv_names_.size() * sizeof(zend_string*)));
        for (std::size_t i = 0; i < cv_names_.size(); ++i) op_->vars[i] = intern(cv_names_[i]);
    }

    // FETCH_DIM_W / FETCH_OBJ_W chain over the first `count` steps of
    // `place`'s path; returns the VAR. `by_ref`: the last fetch makes a
    // reference (ZEND_FETCH_REF, so that a reference to a typed property
    // keeps the property's type).
    Value fetch_for_write(const ir::Place& place, std::size_t count, SourceLocation loc, bool by_ref = false) {
        Value cur = place.base;
        for (std::size_t i = 0; i < count; ++i) {
            Value next = fresh_temp(IS_VAR);
            zend_op* o = fetch_op(ZEND_FETCH_DIM_W, ZEND_FETCH_OBJ_W, cur, place.path[i], loc);
            if (by_ref && i + 1 == count && is_property(place.path[i])) o->extended_value |= ZEND_FETCH_REF;
            o->result_type = IS_VAR;
            o->result.var = next.index;
            cur = next;
        }
        return cur;
    }

    // FETCH_DIM_R / FETCH_OBJ_R chain over `place`'s path into `result`
    // (a fresh TMP if none).
    Value fetch_for_read(const ir::Place& place, Value result, SourceLocation loc) {
        Value cur = place.base;
        for (std::size_t i = 0; i < place.path.size(); ++i) {
            bool last = i + 1 == place.path.size();
            Value next = last && !result.is_none() ? result : fresh_temp(IS_TMP_VAR);
            zend_op* o = fetch_op(ZEND_FETCH_DIM_R, ZEND_FETCH_OBJ_R, cur, place.path[i], loc);
            set_result(o, next);
            cur = next;
        }
        return cur;
    }

    void send(const ir::Arg& arg, std::uint32_t num, SourceLocation loc) {
        if (arg.ref && arg.record) {
            // A record by reference: its object, by value. A nested record
            // is a readonly property, which cannot be referenced.
            ir::Arg value{arg.ref->path.empty() ? arg.ref->base : fetch_for_read(*arg.ref, Value::none(), loc)};
            send(value, num, loc);
            return;
        }
        if (arg.ref) {
            Value v = fetch_for_write(*arg.ref, arg.ref->path.size(), loc, true);
            zend_op* o = new_op(ZEND_SEND_REF, loc);
            set_operand(o->op1, o->op1_type, v);
            o->op2.num = num;
            o->result.var = EX_NUM_TO_VAR(num - 1);
            return;
        }
        const Value& v = arg.value;
        bool by_var = v.kind == Value::Kind::Var || (v.kind == Value::Kind::Temp && temp_kind_[v.index] == IS_VAR);
        zend_op* o = new_op(by_var ? ZEND_SEND_VAR : ZEND_SEND_VAL, loc);
        set_operand(o->op1, o->op1_type, v);
        o->op2.num = num;
        o->result.var = EX_NUM_TO_VAR(num - 1);
    }

    // Call of an internal (runtime or PHP) function known at compile time.
    std::string call_known(std::string_view name, const std::vector<ir::Arg>& args, const Value& result,
                           SourceLocation loc) {
        zend_string* lcname = intern(name);
        auto* fbc = static_cast<zend_function*>(zend_hash_find_ptr(CG(function_table), lcname));
        if (!fbc) return std::format("runtime function {} is not available", name);
        auto argc = static_cast<std::uint32_t>(args.size());
        if (call_frameless(fbc, args, result, loc)) return {};

        zend_op* init = new_op(ZEND_INIT_FCALL, loc);
        init->extended_value = argc;
        init->op1.num = zend_vm_calc_used_stack(argc, fbc);
        init->op2_type = IS_CONST;
        zval zv;
        ZVAL_STR(&zv, lcname);
        init->op2.constant = add_literal(&zv);
        init->result.num = cache_slot();
        zend_op init_copy = *init;  // new_op may reallocate the opcode array

        for (std::uint32_t i = 0; i < argc; ++i) send(args[i], i + 1, loc);

        zend_op* do_call = new_op(zend_get_call_op(&init_copy, fbc), loc);
        if (!result.is_none()) set_result(do_call, result, IS_VAR);
        return {};
    }

    // Index of a frameless handler in PHP's table, as PHP's compiler finds it
    // (the table ends with nullptr); UINT32_MAX if it is not there.
    // Index of the first PASIC frameless handler (record_assign's), or -1.
    static std::int64_t frameless_base() {
        auto* fbc = static_cast<zend_function*>(zend_hash_str_find_ptr(CG(function_table), ZEND_STRL("pasic\\runtime\\record_assign")));
        const zend_frameless_function_info* info = fbc ? frameless_info(fbc, 2) : nullptr;
        std::uint32_t index = info ? frameless_index(info->handler) : UINT32_MAX;
        return index == UINT32_MAX ? -1 : index;
    }

    static std::uint32_t frameless_index(void* handler) {
        for (std::uint32_t i = 0; zend_flf_handlers && zend_flf_handlers[i]; ++i) {
            if (zend_flf_handlers[i] == handler) return i;
        }
        return UINT32_MAX;
    }

    // The frameless variant of an internal function for `argc` arguments, if
    // it has one.
    static const zend_frameless_function_info* frameless_info(const zend_function* fbc, std::size_t argc) {
        if (fbc->type != ZEND_INTERNAL_FUNCTION || !fbc->internal_function.frameless_function_infos) return nullptr;
        for (const auto* info = fbc->internal_function.frameless_function_infos; info->handler; ++info) {
            if (info->num_args == argc) return info;
        }
        return nullptr;
    }

    // A call as FRAMELESS_ICALL_n (PHP 8.4): no call frame, the arguments are
    // the operands. Only for by-value arguments; records count as values,
    // since they are passed as their objects. False if not possible.
    bool call_frameless(const zend_function* fbc, const std::vector<ir::Arg>& args, const Value& result,
                        SourceLocation loc) {
        if (args.size() > 3) return false;
        const zend_frameless_function_info* info = frameless_info(fbc, args.size());
        if (!info) return false;
        std::uint32_t index = frameless_index(info->handler);
        if (index == UINT32_MAX) return false;
        for (const ir::Arg& a : args) {
            if (a.ref && !a.record) return false;
        }
        std::vector<Value> values;
        for (const ir::Arg& a : args) {
            if (!a.ref) values.push_back(a.value);
            else values.push_back(a.ref->path.empty() ? a.ref->base : fetch_for_read(*a.ref, Value::none(), loc));
        }
        zend_op* o = new_op(static_cast<std::uint8_t>(ZEND_FRAMELESS_ICALL_0 + args.size()), loc);
        o->extended_value = index;
        if (values.size() > 0) set_operand(o->op1, o->op1_type, values[0]);
        if (values.size() > 1) set_operand(o->op2, o->op2_type, values[1]);
        // The VM always writes the result: an unused one is a TMP to free.
        Value out = result.is_none() ? fresh_temp(IS_TMP_VAR) : result;
        set_result(o, out, IS_TMP_VAR);
        if (values.size() > 2) {
            zend_op* data = new_op(ZEND_OP_DATA, loc);
            set_operand(data->op1, data->op1_type, values[2]);
        }
        if (result.is_none()) {
            zend_op* f = new_op(ZEND_FREE, loc);
            set_operand(f->op1, f->op1_type, out);
        }
        return true;
    }

    void call_named(std::string_view name, std::vector<Value> values, const Value& result, SourceLocation loc) {
        std::vector<ir::Arg> args;
        for (auto& v : values) args.push_back(ir::Arg{std::move(v), std::nullopt});
        std::string err = call_known(name, args, result, loc);
        if (!err.empty() && error_.empty()) error_ = err;
    }

    void call_user(const Instr& in) {
        const std::string& name = names_.procedures[in.callee];
        auto argc = static_cast<std::uint32_t>(in.args.size());
        zend_op* init = new_op(ZEND_INIT_FCALL_BY_NAME, in.loc);
        init->extended_value = argc;
        init->op2_type = IS_CONST;
        init->op2.constant = string_literal(name);
        string_literal(name);  // the lower-case name follows the original
        init->result.num = cache_slot();
        zend_op init_copy = *init;
        for (std::uint32_t i = 0; i < argc; ++i) send(in.args[i], i + 1, in.loc);
        zend_op* do_call = new_op(zend_get_call_op(&init_copy, nullptr), in.loc);
        if (!in.result.is_none()) set_result(do_call, in.result, IS_VAR);
    }

    // \name(args): resolved at run time like PHP's own fully qualified
    // calls. Opaque variables are sent with SEND_VAR_EX (PHP decides between
    // value and reference); everything else by value, so PHP cannot change
    // the type of a typed PASIC variable.
    void call_php(const Instr& in) {
        const std::string& name = in.a.string_value;
        auto argc = static_cast<std::uint32_t>(in.args.size());
        zend_op* init = new_op(ZEND_INIT_FCALL_BY_NAME, in.loc);
        init->extended_value = argc;
        init->op2_type = IS_CONST;
        init->op2.constant = string_literal(name);
        string_literal(lower(name));  // the lower-case name follows the original
        init->result.num = cache_slot();
        zend_op init_copy = *init;
        send_php_args(in);
        zend_op* do_call = new_op(zend_get_call_op(&init_copy, nullptr), in.loc);
        if (!in.result.is_none()) set_result(do_call, in.result, IS_VAR);
    }

    void send_php_args(const Instr& in) {
        auto argc = static_cast<std::uint32_t>(in.args.size());
        for (std::uint32_t i = 0; i < argc; ++i) {
            const ir::Arg& arg = in.args[i];
            zend_op* o;
            if (arg.ref) {  // an opaque variable (the lowering passes no other places)
                o = new_op(ZEND_SEND_VAR_EX, in.loc);
                set_operand(o->op1, o->op1_type, arg.ref->base);
            } else {
                Value v = arg.value;
                bool tmp_ok = v.is_constant() || (v.kind == Value::Kind::Temp && temp_kind_[v.index] == IS_TMP_VAR);
                if (!tmp_ok) {  // CVs and VARs: copy, so they cannot be bound by reference
                    Value t = fresh_temp(IS_TMP_VAR, v.type);
                    zend_op* qm = new_op(ZEND_QM_ASSIGN, in.loc);
                    set_operand(qm->op1, qm->op1_type, v);
                    qm->result_type = IS_TMP_VAR;
                    qm->result.var = t.index;
                    v = t;
                }
                o = new_op(ZEND_SEND_VAL_EX, in.loc);
                set_operand(o->op1, o->op1_type, v);
            }
            o->op2.num = i + 1;
            o->result.var = EX_NUM_TO_VAR(i);
        }
    }

    // FOREACH over a PHP value (designs/FOREACH.md). Normally PHP's own
    // FE_RESET_R / FE_FETCH_R / FE_FREE, with the iterator in a loop VAR and
    // the value fetched straight into its CV. With ON ERROR that does not
    // work: when an error is caught, PHP frees the live loop VARs, and RESUME
    // would continue the loop with a freed iterator. Nor with a GOSUB inside
    // the loop: RETURN jumps to any return site, so the loop VAR would not be
    // defined on every path into the loop (opcache's SSA crashes on that).
    // There the iterator is a PASIC\Runtime\Iteration object in the
    // variable's own CV instead.
    std::string iterate(const Instr& in) {
        std::uint32_t var = in.op == Op::IterBegin ? in.result.index : in.a.index;
        Value iterator = Value::var(var, ir::Type::Opaque);
        auto call = [&](ir::RuntimeFn fn, Value arg, Value& out) {
            out = fresh_temp(IS_VAR, ir::Type::Opaque);
            return call_known(runtime_function_name(fn), {ir::Arg{std::move(arg)}}, out, in.loc);
        };
        if (fn_.traps_errors || fn_.gosub_in_iteration) {  // see above and ir::Function
            Value t;
            std::string err;
            switch (in.op) {
                case Op::IterBegin:
                    err = call(ir::RuntimeFn::IterOpen, in.a, t);
                    assign_cv(var, t, in.loc);
                    return err;
                case Op::IterFetch: {
                    err = call(ir::RuntimeFn::IterNext, iterator, t);
                    zend_op* j = new_op(ZEND_JMPZ, in.loc);
                    set_operand(j->op1, j->op1_type, t);
                    fixups_.emplace_back(op_->last - 1, in.label);
                    if (err.empty()) err = call(ir::RuntimeFn::IterValue, iterator, t);
                    assign_cv(in.result.index, t, in.loc);
                    if (!in.b.is_none()) {
                        if (err.empty()) err = call(ir::RuntimeFn::IterKey, iterator, t);
                        assign_cv(in.b.index, t, in.loc);
                    }
                    return err;
                }
                default:
                    assign_cv(var, Value::null(), in.loc);
                    return {};
            }
        }
        auto [slot_it, fresh] = iter_slots_.try_emplace(var, Value{});
        if (fresh) slot_it->second = fresh_temp(IS_VAR, ir::Type::Opaque);
        std::uint32_t slot = slot_it->second.index;
        switch (in.op) {
            case Op::IterBegin: {
                Value checked;  // error 13 unless an array or Traversable (FE_RESET_R would warn)
                std::string err = call(ir::RuntimeFn::IterCheck, in.a, checked);
                zend_op* r = new_op(ZEND_FE_RESET_R, in.loc);
                set_operand(r->op1, r->op1_type, checked);
                r->result_type = IS_VAR;
                r->result.var = slot;
                fixups_.emplace_back(op_->last - 1, in.label);
                return err;
            }
            case Op::IterFetch: {
                zend_op* f = new_op(ZEND_FE_FETCH_R, in.loc);
                f->op1_type = IS_VAR;
                f->op1.var = slot;
                f->op2_type = IS_CV;
                f->op2.var = EX_NUM_TO_VAR(in.result.index);
                fixups_.emplace_back(op_->last - 1, in.label);
                if (!in.b.is_none()) {
                    Value key = fresh_temp(IS_TMP_VAR, ir::Type::Opaque);
                    set_result(f, key, IS_TMP_VAR);
                    assign_cv(in.b.index, key, in.loc);
                }
                return {};
            }
            default: {
                zend_op* o = new_op(ZEND_FE_FREE, in.loc);
                o->op1_type = IS_VAR;
                o->op1.var = slot;
                // A jump out of the loop: not the end of the VAR's live range.
                if (in.b.kind == Value::Kind::Int && in.b.int_value == 1) o->extended_value = ZEND_FREE_ON_RETURN;
                return {};
            }
        }
    }

    // A class operand of NEW or a static call: CONST name (with its
    // lower-case form) or, for a computed name, a FETCH_CLASS result.
    void class_operand(zend_op* o, const Value& cls, Value fetched) {
        if (cls.kind == Value::Kind::String) {
            o->op1_type = IS_CONST;
            o->op1.constant = string_literal(cls.string_value);
            string_literal(lower(cls.string_value));
        } else {
            o->op1_type = IS_VAR;
            o->op1.var = fetched.index;
        }
    }

    Value fetch_class(const Value& cls, SourceLocation loc) {
        if (cls.kind == Value::Kind::String) return {};
        Value fetched = fresh_temp(IS_VAR);
        zend_op* f = new_op(ZEND_FETCH_CLASS, loc);
        f->op1.num = ZEND_FETCH_CLASS_DEFAULT | ZEND_FETCH_CLASS_EXCEPTION;
        set_operand(f->op2, f->op2_type, cls);
        set_result(f, fetched, IS_VAR);
        return fetched;
    }

    void method_operand(zend_op* o, const Value& name) {
        if (name.kind == Value::Kind::String) {
            o->op2_type = IS_CONST;
            o->op2.constant = string_literal(name.string_value);
            string_literal(lower(name.string_value));
        } else {
            set_operand(o->op2, o->op2_type, name);
        }
    }

    // METHOD and NEW (designs/METHOD.md) with PHP's own call
    // opcodes. The object of an instance call goes through a CV (a check
    // on a TMP would consume it); anything but an object raises error 13.
    std::string call_object(const Instr& in) {
        auto argc = static_cast<std::uint32_t>(in.args.size());
        zend_op* init;
        bool via_object_var = false;
        if (in.op == Op::CallNew) {
            Value fetched = fetch_class(in.a, in.loc);
            init = new_op(ZEND_NEW, in.loc);
            class_operand(init, in.a, fetched);
            if (in.a.kind == Value::Kind::String) init->op2.num = cache_slot();
            set_result(init, in.result, IS_VAR);
        } else if (in.a.type == ir::Type::String) {
            Value fetched = fetch_class(in.a, in.loc);
            init = new_op(ZEND_INIT_STATIC_METHOD_CALL, in.loc);
            class_operand(init, in.a, fetched);
            method_operand(init, in.b);
            init->result.num = cache_slot();
            cache_slot();
        } else {
            Value object = in.a;
            if (object.kind != Value::Kind::Var) {
                if (object_var_ == UINT32_MAX) object_var_ = add_cv(".obj");
                assign_cv(object_var_, object, in.loc);
                object = Value::var(object_var_, ir::Type::Opaque);
                via_object_var = true;
            }
            Value is_object = fresh_temp(IS_TMP_VAR);
            zend_op* tc = new_op(ZEND_TYPE_CHECK, in.loc);
            set_operand(tc->op1, tc->op1_type, object);
            tc->extended_value = MAY_BE_OBJECT;
            set_result(tc, is_object);
            std::uint32_t ok = new_label();
            zend_op* j = new_op(ZEND_JMPNZ, in.loc);
            set_operand(j->op1, j->op1_type, is_object);
            fixups_.emplace_back(op_->last - 1, ok);
            std::string err = call_known(runtime_function_name(ir::RuntimeFn::Raise),
                                         {ir::Arg{Value::of_int(13)}, ir::Arg{Value::of_string("METHOD needs an object")}},
                                         Value{}, in.loc);
            if (!err.empty()) return err;
            place(ok);
            init = new_op(ZEND_INIT_METHOD_CALL, in.loc);
            set_operand(init->op1, init->op1_type, object);
            method_operand(init, in.b);
            init->result.num = cache_slot();
            cache_slot();
        }
        init->extended_value = argc;
        send_php_args(in);
        zend_op* do_call = new_op(ZEND_DO_FCALL, in.loc);
        if (in.op == Op::CallMethod && !in.result.is_none()) set_result(do_call, in.result, IS_VAR);
        if (via_object_var) {  // release the object now, as PHP would
            zend_op* u = new_op(ZEND_UNSET_CV, in.loc);
            u->op1_type = IS_CV;
            u->op1.var = EX_NUM_TO_VAR(object_var_);
        }
        return {};
    }

    void jump(std::uint32_t label, SourceLocation loc) {
        new_op(ZEND_JMP, loc);
        fixups_.emplace_back(op_->last - 1, label);
    }

    // SWITCH_LONG on a CV or constant; non-long values fall through to the
    // next instruction.
    void switch_long(Value v, std::vector<std::pair<std::int64_t, std::uint32_t>> cases, std::uint32_t default_label,
                     SourceLocation loc) {
        if (v.kind == Value::Kind::Int) {
            for (const auto& [key, label] : cases) {
                if (key == v.int_value) {
                    jump(label, loc);
                    return;
                }
            }
            jump(default_label, loc);
            return;
        }
        if (v.kind == Value::Kind::Temp) {
            // SWITCH_LONG does not free its operand; switch on a copy in a CV.
            std::uint32_t cv = add_cv(std::format(".sw{}", cv_names_.size()));
            assign_cv(cv, v, loc);
            v = Value::var(cv, ir::Type::Integer);
        }
        zend_op* o = new_op(ZEND_SWITCH_LONG, loc);
        set_operand(o->op1, o->op1_type, v);
        zval table;
        array_init(&table);
        o->op2_type = IS_CONST;
        o->op2.constant = add_literal(&table);
        switches_.push_back(SwitchFixup{op_->last - 1, std::move(cases), default_label});
    }

    void emit_catch(std::uint32_t try_op) {
        SourceLocation loc = fn_.end_loc.line ? fn_.end_loc : fn_.loc;
        bool local = fn_.local_trap.has_value();
        std::uint32_t exc = local ? exc_var_ : add_cv(".exc");
        std::uint32_t mode = add_cv(".mode");
        std::uint32_t catch_op = op_->last;

        zend_op* c = new_op(ZEND_CATCH, loc);
        c->op1_type = IS_CONST;
        c->op1.constant = string_literal("Throwable");
        string_literal("throwable");
        c->extended_value = cache_slot() | ZEND_LAST_CATCH;
        c->result_type = IS_CV;
        c->result.var = EX_NUM_TO_VAR(exc);

        if (local) {
            // ON LOCAL ERROR: the IR code at local_trap decides (GlobalTrap
            // continues below, Rethrow at the THROW).
            call_named(runtime_function_name(ir::RuntimeFn::ErrorCatch), {Value::var(exc, ir::Type::Integer)},
                       Value::none(), loc);
            assign_cv(fn_.trap_stmt_var, Value::var(stmt_var_, ir::Type::Integer), loc);
            jump(*fn_.local_trap, loc);
            place(global_label_);
        }
        Value trap = fresh_temp(IS_VAR);
        call_named("pasic\\runtime\\error_trap", {Value::var(exc, ir::Type::Integer)}, trap, loc);
        assign_cv(mode, trap, loc);

        std::uint32_t rethrow = local ? rethrow_label_ : new_label();
        std::uint32_t retry = new_label();
        std::uint32_t next = new_label();
        std::vector<std::pair<std::int64_t, std::uint32_t>> modes{{0, retry}, {1, next}};
        for (std::size_t k = 0; k < fn_.resume_labels.size(); ++k) {
            modes.emplace_back(static_cast<std::int64_t>(2 + k), fn_.resume_labels[k]);
        }
        switch_long(Value::var(mode, ir::Type::Integer), modes, rethrow, loc);
        place(rethrow);
        zend_op* t = new_op(ZEND_THROW, loc);
        t->op1_type = IS_CV;
        t->op1.var = EX_NUM_TO_VAR(exc);

        std::vector<std::pair<std::int64_t, std::uint32_t>> starts, nexts;
        for (std::size_t i = 0; i < fn_.resume_points.size(); ++i) {
            starts.emplace_back(static_cast<std::int64_t>(i), fn_.resume_points[i].start);
            nexts.emplace_back(static_cast<std::int64_t>(i), fn_.resume_points[i].next);
        }
        place(retry);
        switch_long(Value::var(stmt_var_, ir::Type::Integer), starts, rethrow, loc);
        jump(rethrow, loc);
        place(next);
        switch_long(Value::var(stmt_var_, ir::Type::Integer), nexts, rethrow, loc);
        jump(rethrow, loc);

        op_->try_catch_array = static_cast<zend_try_catch_element*>(emalloc(sizeof(zend_try_catch_element)));
        op_->try_catch_array[0] = {try_op, catch_op, 0, 0};
        op_->last_try_catch = 1;
    }

    std::string instr(const Instr& in) {
        switch (in.op) {
            case Op::Label:
                place(in.label);
                return {};
            case Op::Assign: {
                zend_op* o = new_op(ZEND_ASSIGN, in.loc);
                set_operand(o->op1, o->op1_type, in.result);
                set_operand(o->op2, o->op2_type, in.a);
                return {};
            }
            case Op::Add: return checked(ZEND_ADD, in, in.a, in.b);
            case Op::Sub: return checked(ZEND_SUB, in, in.a, in.b);
            case Op::Mul: return checked(ZEND_MUL, in, in.a, in.b);
            case Op::Div: binary(ZEND_DIV, in, in.a, in.b); return {};
            case Op::Pow: binary(ZEND_POW, in, in.a, in.b); return {};
            case Op::Mod: binary(ZEND_MOD, in, in.a, in.b); return {};
            case Op::IntDiv: return int_div(in);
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
            case Op::Neg:
                return checked(ZEND_MUL, in, in.a, in.a.type == ir::Type::Double ? Value::of_double(-1.0) : Value::of_int(-1));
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
            case Op::ToDouble:
            case Op::PhpToString: {
                zend_op* o = new_op(ZEND_CAST, in.loc);
                set_operand(o->op1, o->op1_type, in.a);
                o->extended_value = in.op == Op::ToDouble ? IS_DOUBLE : IS_STRING;
                set_result(o, in.result);
                return {};
            }
            case Op::Load:
                fetch_for_read(in.place, in.result, in.loc);
                return {};
            case Op::Store: {
                Value container = fetch_for_write(in.place, in.place.path.size() - 1, in.loc);
                fetch_op(ZEND_ASSIGN_DIM, ZEND_ASSIGN_OBJ, container, in.place.path.back(), in.loc);
                zend_op* data = new_op(ZEND_OP_DATA, in.loc);
                set_operand(data->op1, data->op1_type, in.a);
                return {};
            }
            case Op::Call: {
                if (in.fn == ir::RuntimeFn::RecordClass && in.args.size() == 4) {
                    // The file of the TYPE, for reflection: an index into the module's files.
                    std::vector<ir::Arg> args(in.args.begin(), in.args.begin() + 3);
                    auto file = static_cast<std::size_t>(in.args[3].value.int_value);
                    args.push_back(ir::Arg{Value::of_string(file < module_.files.size() ? module_.files[file] : std::string())});
                    // The frameless handlers' place in PHP's table, which the
                    // compiled code uses: a cached file must run with the same.
                    args.push_back(ir::Arg{Value::of_int(frameless_base())});
                    return call_known(runtime_function_name(in.fn), args, in.result, in.loc);
                }
                std::string err = call_known(runtime_function_name(in.fn), in.args, in.result, in.loc);
                return err.empty() ? error_ : err;
            }
            case Op::CallUser:
                call_user(in);
                return {};
            case Op::CallMethod:
            case Op::CallNew:
                return call_object(in);
            case Op::IterBegin:
            case Op::IterFetch:
            case Op::IterEnd:
                return iterate(in);
            case Op::CallPhp:
                call_php(in);
                return {};
            case Op::ItemGet: return item_get(in);
            case Op::ItemHas: return item_has(in);
            case Op::ItemSet:
            case Op::ItemRemove: return item_write(in);
            case Op::ArrayNew: return array_new(in);
            case Op::Return: {
                zend_op* o = new_op(ZEND_RETURN, in.loc);
                set_operand(o->op1, o->op1_type, in.a.is_none() ? Value::of_int(0) : in.a);
                if (in.a.is_none() && fn_.kind == ir::Function::Kind::Sub) {
                    zval null;
                    ZVAL_NULL(&null);
                    o->op1_type = IS_CONST;
                    o->op1.constant = add_literal(&null);
                }
                return {};
            }
            case Op::Jump:
                jump(in.label, in.loc);
                return {};
            case Op::JumpIfFalse:
            case Op::JumpIfTrue: {
                bool on_true = in.op == Op::JumpIfTrue;
                if (in.a.is_constant()) {  // JMPZ/JMPNZ have no CONST handlers
                    bool truthy = in.a.kind == Value::Kind::Int ? in.a.int_value != 0 : in.a.double_value != 0.0;
                    if (truthy == on_true) jump(in.label, in.loc);
                    return {};
                }
                zend_op* o = new_op(on_true ? ZEND_JMPNZ : ZEND_JMPZ, in.loc);
                set_operand(o->op1, o->op1_type, in.a);
                fixups_.emplace_back(op_->last - 1, in.label);
                return {};
            }
            case Op::Switch: {
                switch_long(in.a, in.cases, in.label, in.loc);
                if (in.a.kind != Value::Kind::Int) jump(in.label, in.loc);
                return {};
            }
            case Op::Gosub: {
                zend_op* o = new_op(ZEND_ASSIGN_DIM, in.loc);
                o->op1_type = IS_CV;
                o->op1.var = EX_NUM_TO_VAR(gosub_var_);
                zend_op* data = new_op(ZEND_OP_DATA, in.loc);
                set_operand(data->op1, data->op1_type, in.a);
                jump(in.label, in.loc);
                return {};
            }
            case Op::GosubReturn:
            case Op::GosubDrop: {
                if (fn_.gosub_returns.empty()) {
                    call_named(runtime_function_name(ir::RuntimeFn::Raise), {Value::of_int(3)}, Value::none(), in.loc);
                    return error_;
                }
                if (site_var_ == UINT32_MAX) site_var_ = add_cv(".site");
                Value popped = fresh_temp(IS_VAR);
                std::vector<ir::Arg> args{ir::Arg{{}, ir::Place{Value::var(gosub_var_, ir::Type::Array), {}}}};
                std::string err = call_known("array_pop", args, popped, in.loc);
                if (!err.empty()) return err;
                assign_cv(site_var_, popped, in.loc);
                // RETURN label: any popped site continues here; an empty stack
                // (array_pop gives null) raises error 3.
                bool drop = in.op == Op::GosubDrop;
                std::uint32_t cont = drop ? new_label() : 0;
                std::vector<std::pair<std::int64_t, std::uint32_t>> cases;
                for (std::size_t i = 0; i < fn_.gosub_returns.size(); ++i) {
                    cases.emplace_back(static_cast<std::int64_t>(i), drop ? cont : fn_.gosub_returns[i]);
                }
                std::uint32_t bad = new_label();
                switch_long(Value::var(site_var_, ir::Type::Integer), cases, bad, in.loc);
                place(bad);
                call_named(runtime_function_name(ir::RuntimeFn::Raise), {Value::of_int(3)}, Value::none(), in.loc);
                if (drop) place(cont);
                return error_;
            }
            case Op::StmtMark:
                assign_cv(stmt_var_, in.a, in.loc);
                return {};
            case Op::GlobalTrap:
                jump(global_label_, in.loc);
                return {};
            case Op::Rethrow:
                jump(rethrow_label_, in.loc);
                return {};
            case Op::ResumeAt: {
                bool next = in.b.int_value != 0;
                std::vector<std::pair<std::int64_t, std::uint32_t>> targets;
                for (std::size_t i = 0; i < fn_.resume_points.size(); ++i) {
                    targets.emplace_back(static_cast<std::int64_t>(i),
                                         next ? fn_.resume_points[i].next : fn_.resume_points[i].start);
                }
                switch_long(in.a, targets, rethrow_label_, in.loc);
                jump(rethrow_label_, in.loc);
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
    const ir::Module& module_;
    const Names& names_;
    std::vector<std::string> cv_names_;
    std::vector<ir::Variable> extra_globals_;
    std::string static_prefix_;
    std::vector<std::uint8_t> temp_kind_;
    std::uint32_t next_temp_ = 0;
    std::vector<std::uint32_t> label_pos_;
    std::uint32_t next_label_ = 0;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> fixups_;
    std::vector<SwitchFixup> switches_;
    std::uint32_t capacity_ = 0;
    std::uint32_t gosub_var_ = UINT32_MAX;
    std::uint32_t site_var_ = UINT32_MAX;
    std::uint32_t stmt_var_ = UINT32_MAX;
    std::uint32_t exc_var_ = UINT32_MAX;  // ON LOCAL ERROR: the caught exception
    std::uint32_t rethrow_label_ = 0;     // ... THROW it on
    std::uint32_t global_label_ = 0;      // ... handled as ON ERROR GOTO
    std::uint32_t overflow_var_ = UINT32_MAX;  // .ovf, see checked()
    std::uint32_t div_a_var_ = UINT32_MAX;     // .diva, .divb, see int_div()
    std::uint32_t div_b_var_ = UINT32_MAX;
    std::uint32_t item_var_ = UINT32_MAX;      // .item, see item_get()
    std::uint32_t object_var_ = UINT32_MAX;    // .obj, see call_object()
    std::map<std::uint32_t, Value> iter_slots_;  // FOREACH iterator variable -> loop VAR, see iterate()
    std::string error_;
};

// Throws ParseError for the diagnostics. While CG(in_compilation) is set,
// the exception takes its file and line from the compiler globals.
void throw_compile_errors(const std::vector<Diagnostic>& diags) {
    // PHP adds " in <file> on line <n>" for the first error; further errors
    // are listed with their positions.
    // Errors in LOADed files name the file; PHP's position is the main file's.
    auto where = [](const Diagnostic& d) {
        return d.file.empty() ? std::format("line {}:{}", d.loc.line, d.loc.column)
                              : std::format("{}:{}:{}", d.file, d.loc.line, d.loc.column);
    };
    std::string message = diags.front().message;
    if (diags.size() > 1) {
        message += std::format(" (and {} more)", diags.size() - 1);
        for (std::size_t i = 1; i < diags.size(); ++i) message += std::format("\n  {}: {}", where(diags[i]), diags[i].message);
        message += "\n ";
    }
    // The exception takes file and line from the compiler globals: point
    // them at the first error, also when it is in a LOADed file.
    zend_string* original = CG(compiled_filename);
    if (!diags.front().file.empty()) {
        zend_string* file = zend_string_init(diags.front().file.data(), diags.front().file.size(), 0);
        zend_set_compiled_filename(file);
        zend_string_release(file);
    }
    CG(zend_lineno) = diags.front().loc.line;
    zend_throw_exception(zend_ce_parse_error, message.c_str(), 0);
    if (!diags.front().file.empty()) zend_restore_compiled_filename(original);
}

// Runs the emitter and pass_two; false (and an error message) on failure.
std::string finish(zend_op_array* op_array, Emitter& emitter) {
    zend_op_array* original_active = CG(active_op_array);
    CG(active_op_array) = op_array;
    std::string err = emitter.run();
    if (err.empty()) {
        op_array->line_end = op_array->last ? op_array->opcodes[op_array->last - 1].lineno : op_array->line_start;
        // END SUB / END FUNCTION, for reflection and stack traces.
        if (emitter.end_line() > op_array->line_end) op_array->line_end = emitter.end_line();
        // pass_two() sizes its reallocations from CG(context), which
        // belongs to whatever PHP compilation (if any) is in progress.
        zend_oparray_context saved_context = CG(context);
        std::memset(&CG(context), 0, sizeof(CG(context)));
        CG(context).vars_size = op_array->last_var;
        CG(context).opcodes_size = static_cast<int>(emitter.capacity());
        CG(context).literals_size = op_array->last_literal;
        pass_two(op_array);
        CG(context) = saved_context;
    }
    CG(active_op_array) = original_active;
    return err;
}

zend_op_array* new_function(const ir::Function& fn, const ir::Module& module) {
    auto* op_array = static_cast<zend_op_array*>(zend_arena_alloc(&CG(arena), sizeof(zend_op_array)));
    init_op_array(op_array, ZEND_USER_FUNCTION, 64);
    // Procedures from LOADed .bas files report their own file.
    if (fn.loc.file != 0 && fn.loc.file < module.files.size()) {
        zend_string_release(op_array->filename);
        op_array->filename = zend_string_init(module.files[fn.loc.file].data(), module.files[fn.loc.file].size(), 0);
    }
    op_array->function_name = zend_string_init(fn.name.data(), fn.name.size(), 0);
    op_array->fn_flags |= ZEND_ACC_TOP_LEVEL;
    op_array->line_start = fn.loc.line ? static_cast<std::uint32_t>(fn.loc.line) : 1u;
    // The PHP signature, for PHP callers and reflection: parameters named
    // like PHP variables (N% is $n), and a return type: int, float, or
    // string by the FUNCTION's suffix, void for a SUB. Parameters by
    // reference "prefer" a reference, as for PHP's array_multisort():
    // variables are passed by reference, so the procedure can change them
    // as in PASIC, and expressions by value (PASIC passes them as copies
    // too). The parameters have no PHP types: PHP's JIT takes a typed
    // by-reference parameter to always hold a reference, which a value
    // passed to a "prefer reference" parameter is not. run() converts them
    // instead.
    auto n = static_cast<std::uint32_t>(fn.params.size());
    op_array->num_args = n;
    op_array->required_num_args = n;
    std::uint32_t result_mask = fn.kind == ir::Function::Kind::Sub ? MAY_BE_VOID : 0;  // the handler: none
    if (fn.kind == ir::Function::Kind::Function) {
        result_mask = fn.result_var ? php_type_mask(fn.vars[*fn.result_var].type) : 0;
    }
    // With a return type, arg_info[-1] holds it (destroy_op_array frees
    // from there); without one, there is no such entry.
    std::uint32_t ret = result_mask ? 1 : 0;
    if (n + ret == 0) return op_array;
    auto* info = static_cast<zend_arg_info*>(ecalloc(n + ret, sizeof(zend_arg_info)));
    if (ret) {
        info[0].type.type_mask = result_mask;
        op_array->fn_flags |= ZEND_ACC_HAS_RETURN_TYPE;
    }
    std::vector<std::string> used;
    for (std::uint32_t i = 0; i < n; ++i) {
        zend_arg_info& a = info[i + ret];
        std::string name = php_identifier(fn.vars[i].name);
        // A% and A$ are different PASIC variables, but one PHP name.
        std::string base = name;
        for (int k = 2; std::ranges::find(used, name) != used.end(); ++k) name = std::format("{}{}", base, k);
        used.push_back(name);
        a.name = zend_string_init(name.data(), name.size(), 0);
        a.type.ptr = nullptr;
        std::uint32_t mode = fn.params[i] ? ZEND_SEND_PREFER_REF : 0;
        a.type.type_mask = static_cast<std::uint32_t>(_ZEND_ARG_INFO_FLAGS(mode, 0, 0));
        // Callers check the first arguments' send mode in fn_flags.
        if (mode && i + 1 <= MAX_ARG_FLAG_NUM) ZEND_SET_ARG_FLAG(reinterpret_cast<zend_function*>(op_array), i + 1, mode);
        a.default_value = nullptr;
    }
    op_array->arg_info = info + ret;
    return op_array;
}

}  // namespace

zend_op_array* compile(std::string_view source, zend_string* path, const ir::LowerOptions& options, SourceReader reader) {
    zend_string* original_filename = CG(compiled_filename);
    bool original_in_compilation = CG(in_compilation);
    zend_set_compiled_filename(path);
    CG(in_compilation) = 1;

    zend_op_array* result = nullptr;
    auto module = compile_to_ir(CompileInput{source, std::string(ZSTR_VAL(path), ZSTR_LEN(path)), std::move(reader)}, options);
    if (!module) {
        throw_compile_errors(module.error());
    } else {
        // Function names: pasic\<name>, lower case without the type suffix
        // (FUNCTION Twice% is pasic\twice), predictable, and callable from
        // PHP code as pasic\twice($n). Two files
        // with the same procedure name cannot be loaded together, as with
        // PHP functions. The ON ERROR handler is internal and named after
        // the file: pasic\.handler:<path>.
        Names names;
        for (const auto& f : module->procedures) names.procedures.push_back("pasic\\" + php_identifier(f.name));
        names.handler = module->handler ? std::format("pasic\\.handler:{}", std::string_view(ZSTR_VAL(path), ZSTR_LEN(path))) : "";
        std::vector<Diagnostic> clashes;
        for (std::size_t i = 0; i < module->procedures.size(); ++i) {
            const std::string& name = names.procedures[i];
            auto* existing = static_cast<zend_function*>(zend_hash_str_find_ptr(CG(function_table), name.data(), name.size()));
            if (!existing) continue;
            const ir::Function& f = module->procedures[i];
            std::string where;
            if (existing->type == ZEND_USER_FUNCTION && existing->op_array.filename) {
                zend_string* file = existing->op_array.filename;
                where = std::format(" (declared in {} on line {})", std::string_view(ZSTR_VAL(file), ZSTR_LEN(file)),
                                    existing->op_array.line_start);
            }
            Diagnostic d{f.loc, std::format("cannot redeclare {} {}: PHP function {} already exists{}",
                                            f.kind == ir::Function::Kind::Function ? "FUNCTION" : "SUB", f.name, name, where)};
            if (f.loc.file != 0 && f.loc.file < module->files.size()) d.file = module->files[f.loc.file];
            clashes.push_back(std::move(d));
        }
        if (!names.handler.empty() && zend_hash_str_exists(CG(function_table), names.handler.data(), names.handler.size())) {
            clashes.push_back(Diagnostic{{1, 1}, "this file is already loaded (its ON ERROR handler exists)"});
        }
        if (!clashes.empty()) {
            throw_compile_errors(clashes);
            CG(in_compilation) = original_in_compilation;
            zend_restore_compiled_filename(original_filename);
            return nullptr;
        }

        // Globals used outside module-level code; main initializes them.
        std::vector<ir::Variable> extra;
        auto collect = [&](const ir::Function& f) {
            for (const auto& v : f.vars) {
                if (!v.global) continue;
                bool known = std::ranges::any_of(module->main.vars, [&](const ir::Variable& m) { return m.name == v.name; }) ||
                             std::ranges::any_of(extra, [&](const ir::Variable& m) { return m.name == v.name; });
                if (!known) extra.push_back(v);
            }
        };
        for (const auto& f : module->procedures) collect(f);
        if (module->handler) collect(*module->handler);
        // STATIC variables: hidden globals private to their procedure.
        for (std::size_t i = 0; i < module->procedures.size(); ++i) {
            for (const auto& v : module->procedures[i].vars) {
                if (!v.is_static) continue;
                ir::Variable g = v;
                g.name = static_global_name(names.procedures[i], v.name);
                g.global = true;
                g.is_static = false;
                extra.push_back(std::move(g));
            }
        }

        std::string err;
        auto add_function = [&](const ir::Function& fn, const std::string& name) {
            if (!err.empty()) return;
            zend_op_array* op_array = new_function(fn, *module);
            if (fn.kind != ir::Function::Kind::Handler) {  // pasic\twice, as PHP names namespaced functions
                zend_string_release(op_array->function_name);
                op_array->function_name = zend_string_init(name.data(), name.size(), 0);
            }
            Emitter emitter(op_array, fn, *module, names);
            emitter.set_static_prefix(name);
            err = finish(op_array, emitter);
            zend_string* key = zend_string_init(name.data(), name.size(), 0);
            if (err.empty() && !zend_hash_add_ptr(CG(function_table), key, op_array)) {
                err = std::format("cannot declare {}", name);
            }
            zend_string_release(key);
            if (!err.empty()) destroy_op_array(op_array);
        };
        for (std::size_t i = 0; i < module->procedures.size(); ++i) add_function(module->procedures[i], names.procedures[i]);
        if (module->handler) add_function(*module->handler, names.handler);

        if (err.empty()) {
            auto* op_array = static_cast<zend_op_array*>(emalloc(sizeof(zend_op_array)));
            init_op_array(op_array, ZEND_USER_FUNCTION, 64);
            op_array->fn_flags |= ZEND_ACC_HEAP_RT_CACHE;
            op_array->line_start = 1;
            Emitter emitter(op_array, module->main, *module, names);
            emitter.set_extra_globals(std::move(extra));
            err = finish(op_array, emitter);
            if (err.empty()) {
                result = op_array;
            } else {
                destroy_op_array(op_array);
                efree(op_array);
            }
        }
        if (!err.empty()) throw_compile_errors({Diagnostic{{1, 1}, "internal compiler error: " + err}});
    }

    CG(in_compilation) = original_in_compilation;
    zend_restore_compiled_filename(original_filename);
    return result;
}

}  // namespace pasic::zend_backend
