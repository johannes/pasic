#include "ir/lower.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace pasic::ir {

using namespace pasic::ast;
using lexer::Suffix;

namespace {

bool is_numeric(Type t) { return t == Type::Integer || t == Type::Double || t == Type::Bool; }

// Name of a statement for diagnostics: the first word of its AST dump.
std::string statement_name(const Statement& s) {
    Printer p;
    s.print(p);
    std::string_view text = p.str();
    std::size_t start = text.find_first_not_of(' ');
    std::size_t end = text.find_first_of(" \n", start);
    return std::string(text.substr(start, end - start));
}

std::unexpected<Diagnostic> type_mismatch(SourceLocation loc) { return make_error(loc, "type mismatch"); }

// QuickBASIC CINT: round half to even; out of range is an overflow.
std::optional<std::int64_t> fold_cint(double d) {
    double r = std::nearbyint(d);
    if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return std::nullopt;
    return static_cast<std::int64_t>(r);
}

}  // namespace

Result<Type> type_of_suffix(Suffix suffix, SourceLocation loc) {
    switch (suffix) {
        case Suffix::String: return Type::String;
        case Suffix::Integer:
        case Suffix::Long: return Type::Integer;
        case Suffix::Double:
        case Suffix::None: return Type::Double;
        case Suffix::Single: return make_error(loc, "single-precision suffix '!' is not supported; use '#'");
        case Suffix::Opaque: return make_error(loc, "opaque '@' values are not supported by the compiler yet");
    }
    return make_error(loc, "invalid type suffix");
}

// ------------------------------------------------------------- emission

void Lowerer::emit(Instr in) {
    if (in.loc.line == 0) in.loc = current_loc_;
    fn_.code.push_back(std::move(in));
}

void Lowerer::place(std::uint32_t label) {
    Instr in(Op::Label);
    in.label = label;
    emit(std::move(in));
}

Value Lowerer::emit_op(Op op, Type type, Value a, Value b, SourceLocation loc) {
    Value result = new_temp(type);
    Instr in(op, loc);
    in.result = result;
    in.a = std::move(a);
    in.b = std::move(b);
    emit(std::move(in));
    return result;
}

Value Lowerer::emit_call(RuntimeFn fn, Type type, std::vector<Value> args, SourceLocation loc) {
    Value result = new_temp(type);
    Instr in(Op::Call, loc);
    in.result = result;
    in.fn = fn;
    in.args = std::move(args);
    emit(std::move(in));
    return result;
}

void Lowerer::emit_call_void(RuntimeFn fn, std::vector<Value> args, SourceLocation loc) {
    Instr in(Op::Call, loc);
    in.fn = fn;
    in.args = std::move(args);
    emit(std::move(in));
}

std::optional<std::uint32_t> Lowerer::loop_exit(LoopKind kind) const {
    for (auto it = loops_.rbegin(); it != loops_.rend(); ++it) {
        if (it->kind == kind) return it->exit;
    }
    return std::nullopt;
}

// ------------------------------------------------------------- names

Result<Value> Lowerer::variable(const NameExpr& name) {
    if (name.has_parens) {
        return make_error(name.loc, std::format("arrays and function calls ({}) are not supported by the compiler yet",
                                                name.name));
    }
    PASIC_TRY(Type type, type_of_suffix(name.suffix, name.loc));
    // A and A# are the same variable (default type double); A% and A& too.
    std::string key = to_upper(name.name);
    key += type == Type::String ? '$' : type == Type::Integer ? '%' : '#';
    auto it = var_index_.find(key);
    if (it != var_index_.end()) return Value::var(it->second, type);
    auto index = static_cast<std::uint32_t>(fn_.vars.size());
    fn_.vars.push_back({key, type, false});
    var_index_.emplace(std::move(key), index);
    return Value::var(index, type);
}

Value Lowerer::hidden_variable(Type type, std::string_view purpose) {
    auto index = static_cast<std::uint32_t>(fn_.vars.size());
    fn_.vars.push_back({std::format(".{}{}", purpose, index), type, true});
    return Value::var(index, type);
}

std::uint32_t Lowerer::label_ref(std::string_view name, SourceLocation loc) {
    std::string key = to_upper(name);
    auto it = labels_.find(key);
    if (it == labels_.end()) {
        it = labels_.emplace(std::move(key), LabelInfo{new_label(), false, loc, std::string(name)}).first;
    }
    return it->second.id;
}

Result<void> Lowerer::define_label(std::string_view name, SourceLocation loc) {
    std::uint32_t id = label_ref(name, loc);
    LabelInfo& info = labels_.find(to_upper(name))->second;
    if (info.defined) return make_error(loc, std::format("duplicate label {}", name));
    info.defined = true;
    place(id);
    return {};
}

Result<void> Lowerer::define_constant(std::string_view name, Suffix suffix, Value value, SourceLocation loc) {
    std::string key = to_upper(name);
    if (constants_.contains(key)) return make_error(loc, std::format("duplicate constant {}", name));
    if (suffix != Suffix::None) {
        PASIC_TRY(Type type, type_of_suffix(suffix, loc));
        PASIC_TRY(value, convert(std::move(value), type, loc));
    }
    constants_.emplace(std::move(key), std::move(value));
    return {};
}

// --------------------------------------------------------- conversions

Result<Value> Lowerer::to_integer(Value v, SourceLocation loc) {
    switch (v.type) {
        case Type::Integer: return v;
        case Type::Bool: return emit_op(Op::BoolToInt, Type::Integer, std::move(v), {}, loc);
        case Type::Double:
            if (v.kind == Value::Kind::Double) {
                auto folded = fold_cint(v.double_value);
                if (!folded) return make_error(loc, "overflow");
                return Value::of_int(*folded);
            }
            return emit_call(RuntimeFn::CInt, Type::Integer, {std::move(v)}, loc);
        case Type::String: return type_mismatch(loc);
    }
    return type_mismatch(loc);
}

Result<Value> Lowerer::convert(Value v, Type target, SourceLocation loc) {
    if (v.type == target) return v;
    if (target == Type::String || v.type == Type::String) return type_mismatch(loc);
    if (target == Type::Integer) return to_integer(std::move(v), loc);
    // target is Double
    if (v.type == Type::Bool) {
        v = emit_op(Op::BoolToInt, Type::Integer, std::move(v), {}, loc);
    }
    if (v.kind == Value::Kind::Int) return Value::of_double(static_cast<double>(v.int_value));
    return emit_op(Op::ToDouble, Type::Double, std::move(v), {}, loc);
}

// --------------------------------------------------------- expressions

Result<Value> Lowerer::expression(const Expression& e) {
    if (auto* n = dynamic_cast<const NumberLiteral*>(&e)) {
        if (n->suffix == Suffix::Single) {
            return make_error(n->loc, "single-precision suffix '!' is not supported; use '#'");
        }
        if (n->is_float) return Value::of_double(n->float_value);
        if (n->suffix == Suffix::Double) return Value::of_double(static_cast<double>(n->int_value));
        return Value::of_int(n->int_value);
    }
    if (auto* s = dynamic_cast<const StringLiteral*>(&e)) return Value::of_string(std::string(s->value));
    if (auto* p = dynamic_cast<const ParenExpr*>(&e)) return expression(*p->inner);
    if (auto* n = dynamic_cast<const NameExpr*>(&e)) {
        if (!n->has_parens) {
            auto c = constants_.find(to_upper(n->name));
            if (c != constants_.end()) {
                if (n->suffix != Suffix::None) {
                    PASIC_TRY(Type type, type_of_suffix(n->suffix, n->loc));
                    if (type != c->second.type) return type_mismatch(n->loc);
                }
                return c->second;
            }
        }
        return variable(*n);
    }
    if (auto* u = dynamic_cast<const UnaryExpr*>(&e)) return unary(*u);
    if (auto* b = dynamic_cast<const BinaryExpr*>(&e)) return binary(*b);
    if (dynamic_cast<const PhpNameExpr*>(&e)) {
        return make_error(e.loc, "PHP calls and constants are not supported by the compiler yet");
    }
    return make_error(e.loc, "expression not supported by the compiler yet");
}

Result<Value> Lowerer::unary(const UnaryExpr& e) {
    PASIC_TRY(Value v, expression(*e.operand));
    if (!is_numeric(v.type)) return type_mismatch(e.loc);
    switch (e.op) {
        case UnaryOp::Plus:
            return v;
        case UnaryOp::Negate:
            if (v.type == Type::Bool) {
                PASIC_TRY(v, to_integer(std::move(v), e.loc));
            }
            if (v.kind == Value::Kind::Int && v.int_value != std::numeric_limits<std::int64_t>::min()) {
                return Value::of_int(-v.int_value);
            }
            if (v.kind == Value::Kind::Double) return Value::of_double(-v.double_value);
            return emit_op(Op::Neg, v.type, std::move(v), {}, e.loc);
        case UnaryOp::Not: {
            PASIC_TRY(Value i, to_integer(std::move(v), e.loc));
            if (i.kind == Value::Kind::Int) return Value::of_int(~i.int_value);
            return emit_op(Op::BitNot, Type::Integer, std::move(i), {}, e.loc);
        }
    }
    return type_mismatch(e.loc);
}

Result<Value> Lowerer::comparison(BinaryOp op, Value a, Value b, SourceLocation loc) {
    if ((a.type == Type::String) != (b.type == Type::String)) return type_mismatch(loc);
    if (a.type == Type::String) {
        // Byte-wise comparison; PHP's == would compare numeric strings numerically.
        a = emit_call(RuntimeFn::StrCmp, Type::Integer, {std::move(a), std::move(b)}, loc);
        b = Value::of_int(0);
    } else {
        if (a.type == Type::Bool) {
            PASIC_TRY(a, to_integer(std::move(a), loc));
        }
        if (b.type == Type::Bool) {
            PASIC_TRY(b, to_integer(std::move(b), loc));
        }
    }
    Op cmp;
    switch (op) {
        case BinaryOp::Eq: cmp = Op::CmpEq; break;
        case BinaryOp::Ne: cmp = Op::CmpNe; break;
        case BinaryOp::Lt: cmp = Op::CmpLt; break;
        case BinaryOp::Le: cmp = Op::CmpLe; break;
        case BinaryOp::Gt: cmp = Op::CmpGt; break;
        default: cmp = Op::CmpGe; break;
    }
    return emit_op(cmp, Type::Bool, std::move(a), std::move(b), loc);
}

Result<Value> Lowerer::binary(const BinaryExpr& e) {
    PASIC_TRY(Value a, expression(*e.left));
    PASIC_TRY(Value b, expression(*e.right));
    SourceLocation loc = e.loc;

    switch (e.op) {
        case BinaryOp::Eq:
        case BinaryOp::Ne:
        case BinaryOp::Lt:
        case BinaryOp::Le:
        case BinaryOp::Gt:
        case BinaryOp::Ge:
            return comparison(e.op, std::move(a), std::move(b), loc);
        default:
            break;
    }

    if (e.op == BinaryOp::Add && (a.type == Type::String || b.type == Type::String)) {
        if (a.type != b.type) return type_mismatch(loc);
        return emit_op(Op::Concat, Type::String, std::move(a), std::move(b), loc);
    }
    if (!is_numeric(a.type) || !is_numeric(b.type)) return type_mismatch(loc);
    if (a.type == Type::Bool) {
        PASIC_TRY(a, to_integer(std::move(a), loc));
    }
    if (b.type == Type::Bool) {
        PASIC_TRY(b, to_integer(std::move(b), loc));
    }

    switch (e.op) {
        case BinaryOp::Add:
        case BinaryOp::Sub:
        case BinaryOp::Mul: {
            // TODO(semantics): integer overflow should raise error 6 instead
            // of producing a double, as PHP arithmetic does.
            Type t = (a.type == Type::Double || b.type == Type::Double) ? Type::Double : Type::Integer;
            Op op = e.op == BinaryOp::Add ? Op::Add : e.op == BinaryOp::Sub ? Op::Sub : Op::Mul;
            return emit_op(op, t, std::move(a), std::move(b), loc);
        }
        case BinaryOp::Div:
        case BinaryOp::Pow: {
            // `/` and `^` always produce doubles.
            if (a.type == Type::Integer && b.type == Type::Integer) {
                PASIC_TRY(a, convert(std::move(a), Type::Double, loc));
            }
            return emit_op(e.op == BinaryOp::Div ? Op::Div : Op::Pow, Type::Double, std::move(a), std::move(b), loc);
        }
        case BinaryOp::IntDiv:
        case BinaryOp::Mod: {
            // Operands are rounded to integers first.
            PASIC_TRY(Value ia, to_integer(std::move(a), loc));
            PASIC_TRY(Value ib, to_integer(std::move(b), loc));
            if (e.op == BinaryOp::IntDiv) {
                return emit_call(RuntimeFn::IntDiv, Type::Integer, {std::move(ia), std::move(ib)}, loc);
            }
            return emit_op(Op::Mod, Type::Integer, std::move(ia), std::move(ib), loc);
        }
        case BinaryOp::And:
        case BinaryOp::Or:
        case BinaryOp::Xor:
        case BinaryOp::Eqv:
        case BinaryOp::Imp: {
            PASIC_TRY(Value ia, to_integer(std::move(a), loc));
            PASIC_TRY(Value ib, to_integer(std::move(b), loc));
            switch (e.op) {
                case BinaryOp::And: return emit_op(Op::BitAnd, Type::Integer, std::move(ia), std::move(ib), loc);
                case BinaryOp::Or: return emit_op(Op::BitOr, Type::Integer, std::move(ia), std::move(ib), loc);
                case BinaryOp::Xor: return emit_op(Op::BitXor, Type::Integer, std::move(ia), std::move(ib), loc);
                case BinaryOp::Eqv: {
                    Value x = emit_op(Op::BitXor, Type::Integer, std::move(ia), std::move(ib), loc);
                    return emit_op(Op::BitNot, Type::Integer, std::move(x), {}, loc);
                }
                default: {  // IMP: (NOT a) OR b
                    Value na = emit_op(Op::BitNot, Type::Integer, std::move(ia), {}, loc);
                    return emit_op(Op::BitOr, Type::Integer, std::move(na), std::move(ib), loc);
                }
            }
        }
        default:
            return make_error(loc, "operator not supported by the compiler yet");
    }
}

Result<void> Lowerer::branch_if(const Expression& cond, bool when_true, std::uint32_t label) {
    PASIC_TRY(Value v, expression(cond));
    if (v.type == Type::String) return type_mismatch(cond.loc);
    Instr in(when_true ? Op::JumpIfTrue : Op::JumpIfFalse);
    in.a = std::move(v);
    in.label = label;
    in.loc = cond.loc;
    emit(std::move(in));
    return {};
}

// ---------------------------------------------------------- statements

Result<void> Lowerer::statements(const StmtList& body) {
    for (const auto& s : body) {
        SourceLocation saved = current_loc_;
        current_loc_ = s->loc;
        const Statement& stmt = *s;
        auto it = lowerings_.find(std::type_index(typeid(stmt)));
        Result<void> r = it != lowerings_.end()
                             ? it->second(*this, *s)
                             : make_error(s->loc, std::format("{} is not supported by the compiler yet", statement_name(*s)));
        current_loc_ = saved;
        if (!r) diagnostics_.push_back(std::move(r.error()));
    }
    return {};
}

void Lowerer::register_statement(std::type_index type, StatementFn fn) { lowerings_[type] = std::move(fn); }

std::expected<Module, std::vector<Diagnostic>> Lowerer::lower(const Program& program) {
    fn_ = {};
    var_index_.clear();
    constants_.clear();
    labels_.clear();
    loops_.clear();
    diagnostics_.clear();

    (void)statements(program.body);
    Instr end(Op::End);
    end.loc = program.body.empty() ? SourceLocation{1, 1} : program.body.back()->loc;
    emit(std::move(end));

    for (const auto& [name, info] : labels_) {
        if (!info.defined) diagnostics_.push_back({info.first_ref, std::format("label not defined: {}", info.spelling)});
    }
    if (!diagnostics_.empty()) {
        std::ranges::stable_sort(diagnostics_, [](const Diagnostic& a, const Diagnostic& b) {
            return a.loc.line != b.loc.line ? a.loc.line < b.loc.line : a.loc.column < b.loc.column;
        });
        return std::unexpected(std::move(diagnostics_));
    }
    Module module;
    module.main = std::move(fn_);
    return module;
}

// --------------------------------------------- core statement lowerings

namespace {

template <class T>
void add(Lowerer& l, Result<void> (*fn)(Lowerer&, const T&)) {
    l.register_statement(typeid(T), [fn](Lowerer& low, const Statement& s) { return fn(low, static_cast<const T&>(s)); });
}

Result<void> lower_rem(Lowerer&, const RemStmt&) { return {}; }

Result<void> lower_label(Lowerer& l, const LabelStmt& s) { return l.define_label(s.name, s.loc); }

Result<void> lower_assign(Lowerer& l, const AssignStmt& s) {
    auto* target = dynamic_cast<const NameExpr*>(s.target.get());
    if (!target) return make_error(s.loc, "invalid assignment target");
    if (!target->has_parens && l.is_constant(target->name)) {
        return make_error(target->loc, std::format("cannot assign to constant {}", target->name));
    }
    PASIC_TRY(Value var, l.variable(*target));
    PASIC_TRY(Value v, l.expression(*s.value));
    PASIC_TRY(v, l.convert(std::move(v), var.type, s.value->loc));
    Instr in(Op::Assign);
    in.result = var;
    in.a = std::move(v);
    in.loc = s.loc;
    l.emit(std::move(in));
    return {};
}

Result<void> lower_print(Lowerer& l, const PrintStmt& s) {
    if (s.using_format) return make_error(s.loc, "PRINT USING is not supported by the compiler yet");
    for (const auto& item : s.items) {
        switch (item.kind) {
            case PrintItem::Kind::Semicolon: break;
            case PrintItem::Kind::Comma: l.emit_call_void(RuntimeFn::PrintZone, {}, s.loc); break;
            case PrintItem::Kind::Expr: {
                PASIC_TRY(Value v, l.expression(*item.expr));
                if (v.type == Type::Bool) {
                    PASIC_TRY(v, l.to_integer(std::move(v), item.expr->loc));
                }
                RuntimeFn fn = v.type == Type::String    ? RuntimeFn::PrintString
                               : v.type == Type::Integer ? RuntimeFn::PrintInteger
                                                         : RuntimeFn::PrintDouble;
                l.emit_call_void(fn, {std::move(v)}, item.expr->loc);
                break;
            }
        }
    }
    if (s.items.empty() || s.items.back().kind == PrintItem::Kind::Expr) {
        l.emit_call_void(RuntimeFn::PrintNewline, {}, s.loc);
    }
    return {};
}

Result<void> lower_end(Lowerer& l, const EndStmt& s) {
    Instr in(Op::End);
    in.loc = s.loc;
    l.emit(std::move(in));
    return {};
}

Result<void> lower_goto(Lowerer& l, const GotoStmt& s) {
    if (s.gosub) return make_error(s.loc, "GOSUB is not supported by the compiler yet");
    Instr in(Op::Jump);
    in.label = l.label_ref(s.target.name, s.target.loc);
    l.emit(std::move(in));
    return {};
}

Result<void> lower_if(Lowerer& l, const IfStmt& s) {
    std::uint32_t end = l.new_label();
    for (const auto& branch : s.branches) {
        std::uint32_t next = l.new_label();
        PASIC_CHECK(l.branch_if(*branch.condition, false, next));
        PASIC_CHECK(l.statements(branch.body));
        Instr jump(Op::Jump);
        jump.label = end;
        l.emit(std::move(jump));
        l.place(next);
    }
    if (s.else_body) PASIC_CHECK(l.statements(*s.else_body));
    l.place(end);
    return {};
}

Result<void> lower_for(Lowerer& l, const ForStmt& s) {
    PASIC_TRY(Value counter, l.variable(*s.counter));
    if (counter.type == Type::String) return make_error(s.counter->loc, "FOR loop variable must be numeric");
    Type t = counter.type;

    PASIC_TRY(Value start, l.expression(*s.start));
    PASIC_TRY(start, l.convert(std::move(start), t, s.start->loc));
    Instr init(Op::Assign);
    init.result = counter;
    init.a = std::move(start);
    l.emit(std::move(init));

    // The limit and step are evaluated once, before the loop.
    PASIC_TRY(Value limit_v, l.expression(*s.end));
    PASIC_TRY(limit_v, l.convert(std::move(limit_v), t, s.end->loc));
    // Non-constant limits are copied: the body may change the variables
    // they were computed from, but QuickBASIC uses the initial value.
    Value limit = limit_v;
    if (!limit_v.is_constant()) {
        limit = l.hidden_variable(t, "for_limit");
        Instr save(Op::Assign);
        save.result = limit;
        save.a = std::move(limit_v);
        l.emit(std::move(save));
    }

    Value step = t == Type::Integer ? Value::of_int(1) : Value::of_double(1.0);
    if (s.step) {
        PASIC_TRY(Value step_v, l.expression(*s.step));
        PASIC_TRY(step_v, l.convert(std::move(step_v), t, s.step->loc));
        if (step_v.is_constant()) {
            step = std::move(step_v);
        } else {
            step = l.hidden_variable(t, "for_step");
            Instr save(Op::Assign);
            save.result = step;
            save.a = std::move(step_v);
            l.emit(std::move(save));
        }
    }

    std::uint32_t top = l.new_label();
    std::uint32_t exit = l.new_label();
    l.place(top);

    auto exit_if = [&](Op cmp) {
        Value c = l.emit_op(cmp, Type::Bool, counter, limit, s.loc);
        Instr j(Op::JumpIfTrue);
        j.a = std::move(c);
        j.label = exit;
        l.emit(std::move(j));
    };
    if (step.is_constant()) {
        bool negative = step.kind == Value::Kind::Int ? step.int_value < 0 : step.double_value < 0;
        exit_if(negative ? Op::CmpLt : Op::CmpGt);
    } else {
        std::uint32_t neg = l.new_label();
        std::uint32_t body = l.new_label();
        Value is_neg = l.emit_op(Op::CmpLt, Type::Bool, step, t == Type::Integer ? Value::of_int(0) : Value::of_double(0.0), s.loc);
        Instr j(Op::JumpIfTrue);
        j.a = std::move(is_neg);
        j.label = neg;
        l.emit(std::move(j));
        exit_if(Op::CmpGt);
        Instr to_body(Op::Jump);
        to_body.label = body;
        l.emit(std::move(to_body));
        l.place(neg);
        exit_if(Op::CmpLt);
        l.place(body);
    }

    l.push_loop(Lowerer::LoopKind::For, exit);
    Result<void> body_result = l.statements(s.body);
    l.pop_loop();
    PASIC_CHECK(body_result);

    Value next = l.emit_op(Op::Add, t, counter, step, s.loc);
    Instr inc(Op::Assign);
    inc.result = counter;
    inc.a = std::move(next);
    l.emit(std::move(inc));
    Instr back(Op::Jump);
    back.label = top;
    l.emit(std::move(back));
    l.place(exit);
    return {};
}

Result<void> lower_while(Lowerer& l, const WhileStmt& s) {
    std::uint32_t top = l.new_label();
    std::uint32_t exit = l.new_label();
    l.place(top);
    PASIC_CHECK(l.branch_if(*s.condition, false, exit));
    PASIC_CHECK(l.statements(s.body));
    Instr back(Op::Jump);
    back.label = top;
    l.emit(std::move(back));
    l.place(exit);
    return {};
}

Result<void> lower_do(Lowerer& l, const DoStmt& s) {
    std::uint32_t top = l.new_label();
    std::uint32_t exit = l.new_label();
    l.place(top);
    if (s.test == DoStmt::Test::PreWhile) PASIC_CHECK(l.branch_if(*s.condition, false, exit));
    if (s.test == DoStmt::Test::PreUntil) PASIC_CHECK(l.branch_if(*s.condition, true, exit));
    l.push_loop(Lowerer::LoopKind::Do, exit);
    Result<void> body_result = l.statements(s.body);
    l.pop_loop();
    PASIC_CHECK(body_result);
    if (s.test == DoStmt::Test::PostWhile) {
        PASIC_CHECK(l.branch_if(*s.condition, true, top));
    } else if (s.test == DoStmt::Test::PostUntil) {
        PASIC_CHECK(l.branch_if(*s.condition, false, top));
    } else {
        Instr back(Op::Jump);
        back.label = top;
        l.emit(std::move(back));
    }
    l.place(exit);
    return {};
}

Result<void> lower_exit(Lowerer& l, const ExitStmt& s) {
    std::optional<std::uint32_t> target;
    if (s.kind == ExitStmt::Kind::For) target = l.loop_exit(Lowerer::LoopKind::For);
    else if (s.kind == ExitStmt::Kind::Do) target = l.loop_exit(Lowerer::LoopKind::Do);
    else return make_error(s.loc, "EXIT SUB/FUNCTION is not supported by the compiler yet");
    if (!target) {
        return make_error(s.loc, s.kind == ExitStmt::Kind::For ? "EXIT FOR not within FOR" : "EXIT DO not within DO");
    }
    Instr j(Op::Jump);
    j.label = *target;
    l.emit(std::move(j));
    return {};
}

Result<void> lower_const(Lowerer& l, const ConstStmt& s) {
    for (const auto& def : s.defs) {
        PASIC_TRY(Value v, l.expression(*def.value));
        if (!v.is_constant()) {
            return make_error(def.value->loc, "CONST value must be a constant expression");
        }
        PASIC_CHECK(l.define_constant(def.name, def.suffix, std::move(v), s.loc));
    }
    return {};
}

}  // namespace

Lowerer::Lowerer() {
    add<RemStmt>(*this, lower_rem);
    add<LabelStmt>(*this, lower_label);
    add<AssignStmt>(*this, lower_assign);
    add<PrintStmt>(*this, lower_print);
    add<EndStmt>(*this, lower_end);
    add<GotoStmt>(*this, lower_goto);
    add<IfStmt>(*this, lower_if);
    add<ForStmt>(*this, lower_for);
    add<WhileStmt>(*this, lower_while);
    add<DoStmt>(*this, lower_do);
    add<ExitStmt>(*this, lower_exit);
    add<ConstStmt>(*this, lower_const);
}

}  // namespace pasic::ir
