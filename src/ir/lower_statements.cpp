// Lowerings of the core statements, registered by AST node type.

module;

#include "common/macros.hpp"


module pasic.ir;

import std;

import :lower;

namespace pasic::ir {

using namespace pasic::ast;
using lexer::Suffix;

namespace {

template <class T>
void add(Lowerer& l, Result<void> (*fn)(Lowerer&, const T&)) {
    l.register_statement(typeid(T), [fn](Lowerer& low, const Statement& s) { return fn(low, static_cast<const T&>(s)); });
}

Result<void> nothing(Lowerer&, const Statement&) { return {}; }

template <class T>
void add_nothing(Lowerer& l) {
    l.register_statement(typeid(T), nothing);
}

Value int_or(Lowerer&, std::int64_t v) { return Value::of_int(v); }

// An optional integer argument; `fallback` when omitted.
Result<Value> optional_int(Lowerer& l, const ExprPtr& e, std::int64_t fallback) {
    if (!e) return int_or(l, fallback);
    PASIC_TRY(Value v, l.expression(*e));
    if (v.type == Type::String) return make_error(e->loc, "type mismatch");
    return l.to_integer(std::move(v), e->loc);
}

Result<void> lower_label(Lowerer& l, const LabelStmt& s) { return l.define_label(s.name, s.loc); }

// MID$(target$, start[, length]) = replacement
Result<void> lower_mid_assign(Lowerer& l, const NameExpr& mid, const Expression& value, SourceLocation loc) {
    if (mid.args.size() < 2 || mid.args.size() > 3) return make_error(mid.loc, "MID$ statement expects a variable, a start, and an optional length");
    PASIC_TRY(LValue target, l.lvalue(*mid.args[0]));
    if (target.type.type != Type::String) return make_error(mid.args[0]->loc, "MID$ statement needs a string variable");
    target = l.stable(std::move(target));
    PASIC_TRY(Value start, l.expression_as(*mid.args[1], Type::Integer));
    Value length = Value::of_int(-1);
    if (mid.args.size() == 3) {
        PASIC_TRY(length, l.expression_as(*mid.args[2], Type::Integer));
    }
    PASIC_TRY(Value repl, l.expression_as(value, Type::String));
    Value old = l.load(target, loc);
    Value result = l.emit_call(RuntimeFn::MidAssign, Type::String, {std::move(old), std::move(start), std::move(length), std::move(repl)}, loc);
    return l.store(target, std::move(result), loc);
}

Result<void> lower_assign(Lowerer& l, const AssignStmt& s) {
    if (auto* n = dynamic_cast<const NameExpr*>(s.target.get());
        n && n->has_parens && n->suffix == lexer::Suffix::String && iequals(n->name, "MID")) {
        return lower_mid_assign(l, *n, *s.value, s.loc);
    }
    if (auto* n = dynamic_cast<const NameExpr*>(s.target.get()); n && iequals(n->name, "ITEM") && l.is_php_array_function(*n)) {
        return l.item_assign(*n, *s.value, s.loc);
    }
    PASIC_TRY(LValue target, l.lvalue(*s.target));
    if (target.type.type == Type::Record) {
        // From a record of the same TYPE, or from an opaque value holding
        // a record object of its class (designs/RECORDCLASSES.md).
        if (auto st = l.variable_type(*s.value); st && st->type == Type::Record) {
            PASIC_TRY(LValue source, l.lvalue(*s.value));
            if (source.type != target.type) return make_error(s.value->loc, "type mismatch");
            Value v = l.load(source, s.value->loc);
            return l.store(target, std::move(v), s.loc);
        }
        PASIC_TRY(Value v, l.expression(*s.value));
        if (v.type != Type::Opaque) return make_error(s.value->loc, "type mismatch");
        return l.store(target, std::move(v), s.loc);
    }
    PASIC_TRY(Value v, l.expression(*s.value));
    // A record goes into an opaque variable as a copy (store converts it).
    if ((v.type == Type::Record && target.type.type != Type::Opaque) || v.type == Type::Array) {
        return make_error(s.value->loc, "type mismatch");
    }
    return l.store(target, std::move(v), s.value->loc);
}

Result<void> lower_call(Lowerer& l, const CallStmt& s) { return l.call_procedure(s.name, s.args, s.loc); }

// ----------------------------------------------------------- output

Result<Value> output_channel(Lowerer& l, const ExprPtr& file, bool printer, SourceLocation loc,
                             std::string_view what) {
    if (printer) {
        PASIC_CHECK(l.require_console(loc, what));
        return Value::of_int(-1);
    }
    if (!file) return Value::of_int(0);
    return l.channel(*file);
}

// TAB(n) and SPC(n) inside PRINT.
const NameExpr* print_function(const Expression& e, std::string_view name) {
    auto* n = dynamic_cast<const NameExpr*>(&e);
    if (n && n->suffix == Suffix::None && n->has_parens && n->args.size() == 1 && iequals(n->name, name)) return n;
    return nullptr;
}

Result<void> lower_print(Lowerer& l, const PrintStmt& s) {
    Value chan;
    if (s.image) {
        // IPRINT (designs/GRAPHICS.md): channel -2, the graphics screen.
        PASIC_CHECK(l.require_graphics(s.loc, "IPRINT"));
        std::vector<Value> args{Value::of_int(s.position ? 1 : 0)};
        if (s.position) {
            PASIC_CHECK(l.graphics_point(*s.position, args));
        } else {
            args.insert(args.end(), {Value::of_double(0), Value::of_double(0), Value::of_int(0)});
        }
        l.emit_call_void(RuntimeFn::TextPosition, std::move(args), s.loc);
        chan = Value::of_int(-2);
    } else {
        PASIC_TRY(chan, output_channel(l, s.file, s.printer, s.loc, "LPRINT"));
    }
    if (s.using_format) {
        PASIC_TRY(Value fmt, l.expression(*s.using_format));
        if (fmt.type != Type::String) return make_error(s.using_format->loc, "type mismatch");
        l.emit_call_void(RuntimeFn::UsingBegin, {chan, std::move(fmt)}, s.loc);
        for (const auto& item : s.items) {
            if (item.kind != PrintItem::Kind::Expr) continue;
            PASIC_TRY(Value v, l.expression(*item.expr));
            if (v.type == Type::String) {
                l.emit_call_void(RuntimeFn::UsingString, {chan, std::move(v)}, item.expr->loc);
            } else if (v.type == Type::Opaque) {
                l.emit_call_void(RuntimeFn::UsingValue, {chan, std::move(v)}, item.expr->loc);
            } else {
                PASIC_TRY(v, l.convert(std::move(v), Type::Double, item.expr->loc));
                l.emit_call_void(RuntimeFn::UsingNumber, {chan, std::move(v)}, item.expr->loc);
            }
        }
        l.emit_call_void(RuntimeFn::UsingEnd, {chan}, s.loc);
    } else {
        for (const auto& item : s.items) {
            switch (item.kind) {
                case PrintItem::Kind::Semicolon: break;
                case PrintItem::Kind::Comma: l.emit_call_void(RuntimeFn::PrintZone, {chan}, s.loc); break;
                case PrintItem::Kind::Expr: {
                    const NameExpr* tab = print_function(*item.expr, "TAB");
                    const NameExpr* spc = print_function(*item.expr, "SPC");
                    if (tab || spc) {
                        const NameExpr* f = tab ? tab : spc;
                        PASIC_TRY(Value n, optional_int(l, f->args[0], 0));
                        l.emit_call_void(tab ? RuntimeFn::PrintTab : RuntimeFn::PrintSpc, {chan, std::move(n)}, f->loc);
                        break;
                    }
                    PASIC_TRY(Value v, l.expression(*item.expr));
                    if (v.type == Type::Bool) {
                        PASIC_TRY(v, l.to_integer(std::move(v), item.expr->loc));
                    }
                    if (v.type == Type::Record || v.type == Type::Array) return make_error(item.expr->loc, "type mismatch");
                    // A PHP value prints as PHP's echo prints it: no blanks
                    // around numbers, "" for null, "1" or "" for booleans.
                    if (v.type == Type::Opaque) v = l.emit_op(Op::PhpToString, Type::String, std::move(v), {}, item.expr->loc);
                    RuntimeFn fn = v.type == Type::String    ? RuntimeFn::PrintString
                                   : v.type == Type::Integer ? RuntimeFn::PrintInteger
                                   : v.width == 32           ? RuntimeFn::PrintSingle
                                                             : RuntimeFn::PrintDouble;
                    l.emit_call_void(fn, {chan, std::move(v)}, item.expr->loc);
                    break;
                }
            }
        }
    }
    if (s.items.empty() || s.items.back().kind == PrintItem::Kind::Expr) {
        l.emit_call_void(RuntimeFn::PrintNewline, {chan}, s.loc);
    }
    return {};
}

Result<void> lower_write(Lowerer& l, const WriteStmt& s) {
    PASIC_TRY(Value chan, output_channel(l, s.file, false, s.loc, "WRITE"));
    for (std::size_t i = 0; i < s.values.size(); ++i) {
        if (i) l.emit_call_void(RuntimeFn::WriteSeparator, {chan}, s.loc);
        PASIC_TRY(Value v, l.expression(*s.values[i]));
        if (v.type == Type::String) {
            l.emit_call_void(RuntimeFn::WriteString, {chan, std::move(v)}, s.loc);
        } else if (v.type == Type::Opaque) {
            l.emit_call_void(RuntimeFn::WriteValue, {chan, std::move(v)}, s.loc);
        } else {
            bool single = v.type == Type::Double && v.width == 32;
            PASIC_TRY(v, l.convert(std::move(v), Type::Double, s.values[i]->loc));
            l.emit_call_void(single ? RuntimeFn::WriteSingle : RuntimeFn::WriteNumber, {chan, std::move(v)}, s.loc);
        }
    }
    l.emit_call_void(RuntimeFn::PrintNewline, {chan}, s.loc);
    return {};
}

// --------------------------------------------------------------- input

Result<void> input_into(Lowerer& l, const Expression& target, Value chan, bool line) {
    PASIC_TRY(LValue lv, l.lvalue(target));
    if (lv.type.type == Type::Record) return make_error(target.loc, "type mismatch");
    Value v = line ? l.emit_call(RuntimeFn::LineInput, Type::String, {std::move(chan)}, target.loc)
              : lv.type.type == Type::String
                  ? l.emit_call(RuntimeFn::InputString, Type::String, {std::move(chan)}, target.loc)
                  : l.emit_call(RuntimeFn::InputNumber, Type::Double, {std::move(chan)}, target.loc);
    if (line && lv.type.type != Type::String) return make_error(target.loc, "LINE INPUT needs a string variable");
    return l.store(lv, std::move(v), target.loc);
}

Result<void> lower_input(Lowerer& l, const InputStmt& s) {
    Value chan = Value::of_int(0);
    if (s.file) {
        PASIC_TRY(chan, l.channel(*s.file));
        chan = l.keep(std::move(chan), "chan");
    } else if (s.line_input) {
        if (s.prompt) l.emit_call_void(RuntimeFn::PrintString, {Value::of_int(0), Value::of_string(std::string(*s.prompt))}, s.loc);
    } else {
        // The field kinds let the host check the line ("Redo from start").
        std::string fields;
        for (const auto& t : s.targets) {
            PASIC_TRY(LValue lv, l.lvalue(*t));
            fields += lv.type.type == Type::String ? 's' : 'n';
        }
        l.emit_call_void(RuntimeFn::InputBegin,
                         {Value::of_string(s.prompt ? std::string(*s.prompt) : std::string()),
                          Value::of_int(s.question_mark ? 1 : 0), Value::of_string(std::move(fields))},
                         s.loc);
    }
    for (const auto& t : s.targets) PASIC_CHECK(input_into(l, *t, chan, s.line_input));
    return {};
}

// --------------------------------------------------------- control flow

Result<void> lower_end(Lowerer& l, const EndStmt& s) { return l.end_program(s.loc); }

Result<void> lower_goto(Lowerer& l, const GotoStmt& s) {
    if (s.gosub) return l.gosub(s.target, s.loc);
    l.goto_label(s.target, s.loc);
    return {};
}

Result<void> lower_return(Lowerer& l, const ReturnStmt& s) {
    if (s.target) {
        // RETURN label: leaves the subroutine and continues at the label.
        l.emit(Instr(Op::GosubDrop, s.loc));
        l.goto_label(*s.target, s.loc);
        return {};
    }
    l.gosub_return(s.loc);
    return {};
}

Result<void> lower_on_goto(Lowerer& l, const OnGotoStmt& s) {
    PASIC_TRY(Value v, l.expression(*s.selector));
    if (v.type == Type::String) return make_error(s.selector->loc, "type mismatch");
    PASIC_TRY(v, l.to_integer(std::move(v), s.selector->loc));
    std::uint32_t after = l.new_label();
    Instr sw(Op::Switch, s.loc);
    sw.a = std::move(v);
    sw.label = after;
    std::vector<std::uint32_t> trampolines;
    for (std::size_t i = 0; i < s.targets.size(); ++i) {
        std::uint32_t target = l.label_ref(s.targets[i].name, s.targets[i].loc);
        if (s.gosub) {
            trampolines.push_back(l.new_label());
            target = trampolines.back();
        }
        sw.cases.emplace_back(static_cast<std::int64_t>(i + 1), target);
    }
    l.emit(std::move(sw));
    std::size_t sw_index = l.function().code.size() - 1;
    for (std::size_t i = 0; i < s.targets.size() && !s.gosub; ++i) {
        l.note_jump(sw_index, i, l.label_ref(s.targets[i].name, s.targets[i].loc), false, s.loc);
    }
    if (s.gosub) {
        Function& fn = l.function();
        for (std::size_t i = 0; i < s.targets.size(); ++i) {
            l.place(trampolines[i]);
            auto site = static_cast<std::int64_t>(fn.gosub_returns.size());
            fn.gosub_returns.push_back(after);
            Instr g(Op::Gosub, s.loc);
            g.a = Value::of_int(site);
            g.label = l.label_ref(s.targets[i].name, s.targets[i].loc);
            std::uint32_t label = g.label;
            l.emit(std::move(g));
            l.note_jump(fn.code.size() - 1, std::nullopt, label, true, s.loc);
        }
    }
    l.place(after);
    return {};
}

Result<void> lower_if(Lowerer& l, const IfStmt& s) {
    std::uint32_t end = l.new_label();
    for (std::size_t i = 0; i < s.branches.size(); ++i) {
        const auto& branch = s.branches[i];
        std::uint32_t next = l.new_label();
        if (i > 0) l.remark();
        PASIC_CHECK(l.branch_if(*branch.condition, false, next));
        PASIC_CHECK(l.statements(branch.body));
        l.jump(end);
        l.place(next);
    }
    if (s.else_body) PASIC_CHECK(l.statements(*s.else_body));
    l.place(end);
    return {};
}

Result<void> lower_select(Lowerer& l, const SelectStmt& s) {
    PASIC_TRY(Value sel, l.expression(*s.selector));
    if (sel.type == Type::Bool) {
        PASIC_TRY(sel, l.to_integer(std::move(sel), s.selector->loc));
    }
    if (sel.type != Type::String && sel.type != Type::Integer && sel.type != Type::Double) {
        return make_error(s.selector->loc, "type mismatch");
    }
    sel = l.keep(std::move(sel), "select");
    std::uint32_t end = l.new_label();
    for (const auto& c : s.cases) {
        std::uint32_t next = l.new_label();
        if (!c.is_else) {
            std::uint32_t body = l.new_label();
            for (const auto& t : c.tests) {
                l.remark();
                PASIC_TRY(Value first, l.expression(*t.first));
                switch (t.kind) {
                    case CaseTest::Kind::Value:
                    case CaseTest::Kind::Is: {
                        BinaryOp op = t.kind == CaseTest::Kind::Is ? t.relation : BinaryOp::Eq;
                        PASIC_TRY(Value c1, l.comparison(op, sel, std::move(first), t.first->loc));
                        Instr j(Op::JumpIfTrue);
                        j.a = std::move(c1);
                        j.label = body;
                        l.emit(std::move(j));
                        break;
                    }
                    case CaseTest::Kind::Range: {
                        std::uint32_t skip = l.new_label();
                        PASIC_TRY(Value below, l.comparison(BinaryOp::Lt, sel, std::move(first), t.first->loc));
                        Instr j1(Op::JumpIfTrue);
                        j1.a = std::move(below);
                        j1.label = skip;
                        l.emit(std::move(j1));
                        PASIC_TRY(Value last, l.expression(*t.last));
                        PASIC_TRY(Value within, l.comparison(BinaryOp::Le, sel, std::move(last), t.last->loc));
                        Instr j2(Op::JumpIfTrue);
                        j2.a = std::move(within);
                        j2.label = body;
                        l.emit(std::move(j2));
                        l.place(skip);
                        break;
                    }
                }
            }
            l.jump(next);
            l.place(body);
        }
        PASIC_CHECK(l.statements(c.body));
        l.jump(end);
        l.place(next);
    }
    l.place(end);
    return {};
}

Result<void> lower_for(Lowerer& l, const ForStmt& s) {
    PASIC_TRY(LValue counter_lv, l.lvalue(*s.counter));
    if (!counter_lv.place.path.empty() || (counter_lv.type.type != Type::Integer && counter_lv.type.type != Type::Double)) {
        return make_error(s.counter->loc, "FOR loop variable must be a numeric variable");
    }
    Value counter = counter_lv.place.base;
    counter.type = counter_lv.type.type;
    Type t = counter.type;

    PASIC_TRY(Value start, l.expression_as(*s.start, t));
    Instr init(Op::Assign);
    init.result = counter;
    init.a = std::move(start);
    l.emit(std::move(init));

    // The limit and step are evaluated once, before the loop.
    PASIC_TRY(Value limit_v, l.expression_as(*s.end, t));
    // Non-constant limits are copied: the body may change the variables
    // they were computed from, but QuickBASIC uses the initial value.
    Value limit = limit_v.is_constant() ? limit_v : Value{};
    if (!limit_v.is_constant()) {
        limit = l.hidden_variable(t, "for_limit");
        Instr save(Op::Assign);
        save.result = limit;
        save.a = std::move(limit_v);
        l.emit(std::move(save));
    }

    Value step = t == Type::Integer ? Value::of_int(1) : Value::of_double(1.0);
    if (s.step) {
        PASIC_TRY(Value step_v, l.expression_as(*s.step, t));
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
    l.remark();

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
        l.jump(body);
        l.place(neg);
        exit_if(Op::CmpLt);
        l.place(body);
    }

    l.push_loop(Lowerer::LoopKind::For, exit);
    Result<void> body_result = l.statements(s.body);
    l.pop_loop();
    PASIC_CHECK(body_result);

    l.remark();
    Value next = l.emit_op(Op::Add, t, counter, step, s.loc);
    Instr inc(Op::Assign);
    inc.result = counter;
    inc.a = std::move(next);
    l.emit(std::move(inc));
    l.jump(top);
    l.place(exit);
    return {};
}

Result<void> lower_foreach(Lowerer& l, const ForEachStmt& s) { return l.foreach(s); }

Result<void> lower_while(Lowerer& l, const WhileStmt& s) {
    std::uint32_t top = l.new_label();
    std::uint32_t exit = l.new_label();
    l.place(top);
    l.remark();
    PASIC_CHECK(l.branch_if(*s.condition, false, exit));
    PASIC_CHECK(l.statements(s.body));
    l.jump(top);
    l.place(exit);
    return {};
}

Result<void> lower_do(Lowerer& l, const DoStmt& s) {
    std::uint32_t top = l.new_label();
    std::uint32_t exit = l.new_label();
    l.place(top);
    if (s.test == DoStmt::Test::PreWhile || s.test == DoStmt::Test::PreUntil) {
        l.remark();
        PASIC_CHECK(l.branch_if(*s.condition, s.test == DoStmt::Test::PreUntil, exit));
    }
    l.push_loop(Lowerer::LoopKind::Do, exit);
    Result<void> body_result = l.statements(s.body);
    l.pop_loop();
    PASIC_CHECK(body_result);
    if (s.test == DoStmt::Test::PostWhile || s.test == DoStmt::Test::PostUntil) {
        l.remark();
        PASIC_CHECK(l.branch_if(*s.condition, s.test == DoStmt::Test::PostWhile, top));
    } else {
        l.jump(top);
    }
    l.place(exit);
    return {};
}

Result<void> lower_exit(Lowerer& l, const ExitStmt& s) {
    if (s.kind == ExitStmt::Kind::Sub || s.kind == ExitStmt::Kind::Function) {
        return l.exit_procedure(s.kind == ExitStmt::Kind::Function, s.loc);
    }
    return l.exit_loop(s.kind == ExitStmt::Kind::For ? Lowerer::LoopKind::For : Lowerer::LoopKind::Do, s.loc);
}

// ------------------------------------------------------ declarations

Result<void> lower_const(Lowerer& l, const ConstStmt& s) {
    if (l.mode() == Lowerer::Mode::Handler) return {};  // defined by the module-level pass
    for (const auto& def : s.defs) {
        if (auto* php = dynamic_cast<const PhpNameExpr*>(def.value.get())) {
            PASIC_CHECK(l.define_php_constant(def.name, def.suffix, *php, s.loc));
            continue;
        }
        PASIC_TRY(Value v, l.expression(*def.value));
        if (!v.is_constant()) {
            return make_error(def.value->loc, "CONST value must be a constant expression");
        }
        PASIC_CHECK(l.define_constant(def.name, def.suffix, std::move(v), s.loc));
    }
    return {};
}

Result<void> lower_dim(Lowerer& l, const DimStmt& s) { return l.declare(s); }
Result<void> lower_scope(Lowerer& l, const ScopeStmt& s) { return l.declare_shared(s); }

Result<void> lower_php_call(Lowerer& l, const PhpCallStmt& s) {
    auto* call = static_cast<const PhpNameExpr*>(s.call.get());
    return l.php_call(*call, false).transform([](Value) {});
}

// LOAD "x.php" runs the file (once) when the statement is reached. LOAD
// "x.bas" is resolved before lowering (pipeline), so one that is left here
// is not at module level.
Result<void> lower_load(Lowerer& l, const LoadStmt& s) {
    std::string lower;
    for (char c : s.path) lower += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (lower.ends_with(".bas")) {
        return make_error(s.loc, "LOAD of a .bas file must be at module level, outside blocks and procedures");
    }
    if (!lower.ends_with(".php")) return make_error(s.loc, "LOAD expects a .bas or .php file");
    l.emit_call_void(RuntimeFn::LoadPhp, {Value::of_string(std::string(s.path))}, s.loc);
    return {};
}

Result<void> lower_procedure_def(Lowerer& l, const ProcedureStmt& s) {
    if (l.mode() == Lowerer::Mode::Procedure) return make_error(s.loc, "SUB and FUNCTION definitions cannot be nested");
    return {};  // lowered as its own function
}

// ------------------------------------------------------ DATA and READ

Result<void> lower_read(Lowerer& l, const ReadStmt& s) {
    for (const auto& t : s.targets) {
        PASIC_TRY(LValue lv, l.lvalue(*t));
        if (lv.type.type == Type::Record) return make_error(t->loc, "type mismatch");
        Value v = lv.type.type == Type::String ? l.emit_call(RuntimeFn::ReadString, Type::String, {}, t->loc)
                                               : l.emit_call(RuntimeFn::ReadNumber, Type::Double, {}, t->loc);
        PASIC_CHECK(l.store(lv, std::move(v), t->loc));
    }
    return {};
}

Result<void> lower_restore(Lowerer& l, const RestoreStmt& s) {
    std::int64_t index = 0;
    if (s.target) {
        PASIC_TRY(index, l.data_index(*s.target));
    }
    l.emit_call_void(RuntimeFn::Restore, {Value::of_int(index)}, s.loc);
    return {};
}

// ------------------------------------------------------- miscellaneous

Result<void> lower_swap(Lowerer& l, const SwapStmt& s) {
    PASIC_TRY(LValue a, l.lvalue(*s.first));
    PASIC_TRY(LValue b, l.lvalue(*s.second));
    if (a.type.type != b.type.type || a.type.record != b.type.record) return make_error(s.loc, "type mismatch");
    if (a.type.type == Type::Record) {
        // The fields change places; each variable keeps its storage.
        l.emit_call_args(RuntimeFn::RecordSwap, {Arg{{}, a.place, true}, Arg{{}, b.place, true}}, s.loc);
        return {};
    }
    // A copy of the first value, also when it is a plain variable (keep()
    // would return the variable itself, and the first store overwrites it).
    Value va = l.load(a, s.loc);
    if (va.kind == Value::Kind::Var) {
        Value copy = l.hidden_variable(va.type, "swap");
        Instr save(Op::Assign, s.loc);
        save.result = copy;
        save.a = std::move(va);
        l.emit(std::move(save));
        va = copy;
    } else {
        va = l.keep(std::move(va), "swap");
    }
    Value vb = l.load(b, s.loc);
    // Places are single-use; evaluate the targets again for the stores.
    PASIC_TRY(LValue a2, l.lvalue(*s.first));
    PASIC_CHECK(l.store(a2, std::move(vb), s.loc));
    PASIC_TRY(LValue b2, l.lvalue(*s.second));
    return l.store(b2, std::move(va), s.loc);
}

Result<void> lower_on_error(Lowerer& l, const OnErrorStmt& s) { return l.on_error(s); }
Result<void> lower_resume(Lowerer& l, const ResumeStmt& s) { return l.resume(s); }

Result<void> lower_error(Lowerer& l, const ErrorStmt& s) {
    PASIC_TRY(Value code, optional_int(l, s.code, 0));
    l.emit_call_void(RuntimeFn::Raise, {std::move(code)}, s.loc);
    return {};
}

Result<void> lower_randomize(Lowerer& l, const RandomizeStmt& s) {
    Value seed;
    if (s.seed) {
        PASIC_TRY(seed, l.expression_as(*s.seed, Type::Double));
    } else {
        seed = l.emit_call(RuntimeFn::Timer, Type::Double, {}, s.loc);
    }
    l.emit_call_void(RuntimeFn::Randomize, {std::move(seed)}, s.loc);
    return {};
}

// --------------------------------------------------------------- files

Result<void> lower_open(Lowerer& l, const OpenStmt& s) {
    PASIC_TRY(Value path, l.expression(*s.path));
    if (path.type != Type::String) return make_error(s.path->loc, "type mismatch");
    PASIC_TRY(Value number, l.channel(*s.number));
    PASIC_TRY(Value reclen, optional_int(l, s.record_length, -1));
    l.emit_call_void(RuntimeFn::Open,
                     {std::move(path), Value::of_int(static_cast<std::int64_t>(s.mode)), std::move(number), std::move(reclen),
                      Value::of_int(static_cast<std::int64_t>(s.access)), Value::of_int(static_cast<std::int64_t>(s.lock))},
                     s.loc);
    return {};
}

Result<void> lower_close(Lowerer& l, const CloseStmt& s) {
    if (s.numbers.empty()) {
        l.emit_call_void(RuntimeFn::Close, {Value::of_int(0)}, s.loc);
        return {};
    }
    for (const auto& n : s.numbers) {
        PASIC_TRY(Value number, l.channel(*n));
        l.emit_call_void(RuntimeFn::Close, {std::move(number)}, s.loc);
    }
    return {};
}

Result<void> lower_field(Lowerer& l, const FieldStmt& s) {
    PASIC_TRY(Value number, l.channel(*s.number));
    number = l.keep(std::move(number), "file");
    Value offset = Value::of_int(0);
    for (const auto& [width_e, var_e] : s.fields) {
        PASIC_TRY(Value width, optional_int(l, width_e, 0));
        PASIC_TRY(LValue var, l.lvalue(*var_e));
        if (var.type.type != Type::String || var.type.length || !var.place.path.empty()) {
            return make_error(var_e->loc, "FIELD needs plain string variables");
        }
        Value w = l.keep(std::move(width), "width");
        Value off = l.keep(offset, "offset");
        std::vector<Arg> args{Arg{number, {}}, Arg{off, {}}, Arg{w, {}}, Arg{{}, var.place}};
        l.emit_call_args(RuntimeFn::Field, std::move(args), s.loc);
        if (off.kind == Value::Kind::Int && w.kind == Value::Kind::Int) {
            offset = Value::of_int(off.int_value + w.int_value);
        } else {
            offset = l.emit_op(Op::Add, Type::Integer, off, w, s.loc);
        }
    }
    return {};
}

Result<void> lower_record_io(Lowerer& l, const RecordIoStmt& s) {
    PASIC_TRY(Value number, l.channel(*s.number));
    PASIC_TRY(Value record, optional_int(l, s.record, -1));
    if (!s.variable) {
        l.emit_call_void(s.put ? RuntimeFn::Put : RuntimeFn::Get, {std::move(number), std::move(record)}, s.loc);
        return {};
    }
    // GET/PUT #n, [record or position], variable: the variable's binary
    // image (MKI$/MKD$/... of each field) is read or written.
    PASIC_TRY(LValue var, l.lvalue(*s.variable));
    var = l.stable(std::move(var));
    if (s.put) {
        PASIC_TRY(Value data, l.encode_bytes(var, s.loc));
        l.emit_call_void(RuntimeFn::PutBytes, {std::move(number), std::move(record), std::move(data)}, s.loc);
        return {};
    }
    number = l.keep(std::move(number), "file");
    record = l.keep(std::move(record), "pos");
    PASIC_TRY(Value size, l.storage_size(var, s.loc));
    Value data = l.keep(l.emit_call(RuntimeFn::GetBytes, Type::String, {number, record, std::move(size)}, s.loc), "data");
    return l.decode_bytes(var, std::move(data), 0, s.loc);
}

Result<void> lower_lset(Lowerer& l, const LsetStmt& s) {
    PASIC_TRY(Value v, l.expression(*s.value));
    if (v.type != Type::String) return make_error(s.value->loc, "type mismatch");
    PASIC_TRY(LValue target, l.lvalue(*s.target));
    if (target.type.type != Type::String) return make_error(s.target->loc, "LSET and RSET need a string variable");
    if (!target.place.path.empty() && target.type.length > 0) {
        // A fixed-length string element or field: its length is known, so
        // LSET is an assignment (which pads or cuts) and RSET pads on the
        // left. Record fields cannot be passed by reference on every backend.
        std::int64_t n = target.type.length;
        if (s.right) {
            Value cut = l.keep(l.emit_call(RuntimeFn::Mid, Type::String, {std::move(v), Value::of_int(1), Value::of_int(n)}, s.loc), "rset");
            Value used = l.emit_call(RuntimeFn::Len, Type::Integer, {cut}, s.loc);
            Value gap = l.emit_op(Op::Sub, Type::Integer, Value::of_int(n), std::move(used), s.loc);
            Value pad = l.emit_call(RuntimeFn::Space, Type::String, {std::move(gap)}, s.loc);
            v = l.emit_op(Op::Concat, Type::String, std::move(pad), std::move(cut), s.loc);
        }
        return l.store(target, std::move(v), s.loc);
    }
    std::vector<Arg> args{Arg{{}, target.place}, Arg{std::move(v), {}}};
    l.emit_call_args(s.right ? RuntimeFn::Rset : RuntimeFn::Lset, std::move(args), s.loc);
    return {};
}

// -------------------------------------------------------- command statements

Result<void> lower_command(Lowerer& l, const CommandStmt& s) {
    const std::string& kw = s.keyword;
    auto arg = [&](std::size_t i, std::int64_t fallback) -> Result<Value> {
        if (i >= s.args.size()) return Value::of_int(fallback);
        return optional_int(l, s.args[i], fallback);
    };
    auto at_most = [&](std::size_t n) -> Result<void> {
        if (s.args.size() > n) return make_error(s.loc, std::format("too many arguments for {}", kw));
        return {};
    };
    if (kw == "METHOD") {
        PASIC_TRY(Value ignored, l.php_object_call(false, s.args, lexer::Suffix::None, false, s.loc));
        (void)ignored;
        return {};
    }
    if (kw == "APPEND" || kw == "REMOVE" || kw == "FROMARRAY") return l.php_array_statement(s);
    if (kw == "ERASE") {
        if (s.args.empty()) return make_error(s.loc, "ERASE expects array names");
        for (const auto& a : s.args) {
            if (!a) return make_error(s.loc, "ERASE expects array names");
            PASIC_CHECK(l.erase(*a));
        }
        return {};
    }
    if (kw == "SEEK") {
        PASIC_TRY(Value number, l.channel(*s.args[0]));
        PASIC_TRY(Value pos, l.expression_as(*s.args[1], Type::Integer));
        l.emit_call_void(RuntimeFn::Seek, {std::move(number), std::move(pos)}, s.loc);
        return {};
    }
    if (kw == "KILL") {
        if (s.args.size() != 1 || !s.args[0]) return make_error(s.loc, "KILL expects a file name");
        PASIC_TRY(Value path, l.expression(*s.args[0]));
        if (path.type != Type::String) return make_error(s.args[0]->loc, "type mismatch");
        l.emit_call_void(RuntimeFn::Kill, {std::move(path)}, s.loc);
        return {};
    }
    // One string argument (NAME takes two).
    auto string_arg = [&](std::size_t i, std::string_view what) -> Result<Value> {
        if (i >= s.args.size() || !s.args[i]) return make_error(s.loc, std::format("{} expects {}", kw, what));
        PASIC_TRY(Value v, l.expression(*s.args[i]));
        if (v.type != Type::String) return make_error(s.args[i]->loc, "type mismatch");
        return v;
    };
    if (kw == "NAME") {
        PASIC_TRY(Value from, string_arg(0, "old$ AS new$"));
        PASIC_TRY(Value to, string_arg(1, "old$ AS new$"));
        l.emit_call_void(RuntimeFn::Name, {std::move(from), std::move(to)}, s.loc);
        return {};
    }
    if (kw == "MKDIR" || kw == "RMDIR" || kw == "CHDIR" || kw == "ENVIRON") {
        PASIC_CHECK(at_most(1));
        PASIC_TRY(Value v, string_arg(0, kw == "ENVIRON" ? "a string \"NAME=value\"" : "a directory name"));
        RuntimeFn fn = kw == "MKDIR" ? RuntimeFn::MkDir : kw == "RMDIR" ? RuntimeFn::RmDir
                     : kw == "CHDIR" ? RuntimeFn::ChDir : RuntimeFn::Environ;
        l.emit_call_void(fn, {std::move(v)}, s.loc);
        return {};
    }
    if (kw == "FILES") {
        PASIC_CHECK(at_most(1));
        Value spec = Value::of_string("");
        if (!s.args.empty()) {
            PASIC_TRY(spec, string_arg(0, "a file specification"));
        }
        l.emit_call_void(RuntimeFn::Files, {std::move(spec)}, s.loc);
        return {};
    }
    if (kw == "RESET") {
        PASIC_CHECK(at_most(0));
        l.emit_call_void(RuntimeFn::Close, {Value::of_int(0)}, s.loc);
        return {};
    }
    if (kw == "CLEAR") {
        // CLEAR [, [stack]]: the DOS memory arguments are evaluated and ignored.
        PASIC_CHECK(at_most(3));
        for (std::size_t i = 0; i < s.args.size(); ++i) PASIC_CHECK(arg(i, 0));
        return l.clear(s.loc);
    }
    if (kw == "TRON" || kw == "TROFF") {
        PASIC_CHECK(at_most(0));
        l.emit_call_void(RuntimeFn::Trace, {Value::of_int(kw == "TRON" ? 1 : 0)}, s.loc);
        return {};
    }
    if (kw == "LOCK" || kw == "UNLOCK") {
        PASIC_TRY(Value number, l.channel(*s.args[0]));
        // The record range is evaluated; the whole file is locked.
        for (std::size_t i = 1; i < s.args.size(); ++i) PASIC_CHECK(arg(i, 0));
        l.emit_call_void(RuntimeFn::Lock, {std::move(number), Value::of_int(kw == "LOCK" ? 1 : 0)}, s.loc);
        return {};
    }
    if (kw == "WIDTH LPRINT") {
        PASIC_CHECK(l.require_console(s.loc, "WIDTH LPRINT"));
        PASIC_TRY(Value width, l.expression_as(*s.args[0], Type::Integer));
        l.emit_call_void(RuntimeFn::PrinterWidth, {std::move(width)}, s.loc);
        return {};
    }
    if (kw == "WIDTH #") {
        PASIC_TRY(Value number, l.channel(*s.args[0]));
        PASIC_TRY(Value width, l.expression_as(*s.args[1], Type::Integer));
        l.emit_call_void(RuntimeFn::FileWidth, {std::move(number), std::move(width)}, s.loc);
        return {};
    }
    if (kw == "SLEEP") {
        // SLEEP n waits n seconds (a key ends it early on the console);
        // SLEEP and SLEEP 0 wait for a key and need the console.
        PASIC_CHECK(at_most(1));
        if (s.args.empty() || !s.args[0]) {
            PASIC_CHECK(l.require_console(s.loc, "SLEEP without a time"));
            l.emit_call_void(RuntimeFn::Sleep, {Value::of_double(0)}, s.loc);
            return {};
        }
        PASIC_TRY(Value seconds, l.expression_as(*s.args[0], Type::Double));
        l.emit_call_void(RuntimeFn::Sleep, {std::move(seconds)}, s.loc);
        return {};
    }
    if (kw == "CLS" || kw == "COLOR" || kw == "SCREEN") {
        PASIC_CHECK(l.require_screen(s.loc, kw));
    } else {
        PASIC_CHECK(l.require_console(s.loc, kw));
    }
    if (kw == "CLS") {
        PASIC_CHECK(at_most(1));
        PASIC_TRY(Value mode, arg(0, -1));
        l.emit_call_void(RuntimeFn::Cls, {std::move(mode)}, s.loc);
    } else if (kw == "LOCATE") {
        PASIC_CHECK(at_most(5));
        PASIC_TRY(Value row, arg(0, -1));
        PASIC_TRY(Value col, arg(1, -1));
        PASIC_TRY(Value cursor, arg(2, -1));
        PASIC_CHECK(arg(3, -1));  // cursor shape: accepted, ignored
        PASIC_CHECK(arg(4, -1));
        l.emit_call_void(RuntimeFn::Locate, {std::move(row), std::move(col), std::move(cursor)}, s.loc);
    } else if (kw == "COLOR") {
        PASIC_CHECK(at_most(3));
        PASIC_TRY(Value fg, arg(0, -1));
        PASIC_TRY(Value bg, arg(1, -1));
        PASIC_CHECK(arg(2, -1));  // border: no effect on a terminal or an image
        l.emit_call_void(RuntimeFn::Color, {std::move(fg), std::move(bg)}, s.loc);
    } else if (kw == "WIDTH") {
        PASIC_CHECK(at_most(2));
        PASIC_TRY(Value cols, arg(0, -1));
        PASIC_TRY(Value rows, arg(1, -1));
        l.emit_call_void(RuntimeFn::Width, {std::move(cols), std::move(rows)}, s.loc);
    } else if (kw == "SCREEN") {
        PASIC_CHECK(at_most(4));
        PASIC_TRY(Value mode, arg(0, -1));
        PASIC_TRY(Value colorswitch, arg(1, -1));
        PASIC_TRY(Value apage, arg(2, -1));
        PASIC_TRY(Value vpage, arg(3, -1));
        l.emit_call_void(RuntimeFn::Screen, {std::move(mode), std::move(colorswitch), std::move(apage), std::move(vpage)},
                         s.loc);
    } else if (kw == "BEEP") {
        PASIC_CHECK(at_most(0));
        l.emit_call_void(RuntimeFn::Beep, {}, s.loc);
    } else if (kw == "VIEW PRINT") {
        PASIC_TRY(Value top, arg(0, 0));
        PASIC_TRY(Value bottom, arg(1, 0));
        l.emit_call_void(RuntimeFn::ViewPrint, {std::move(top), std::move(bottom)}, s.loc);
    } else if (kw == "POKE") {
        if (s.args.size() != 2 || !s.args[0] || !s.args[1]) return make_error(s.loc, "POKE expects an address and a value");
        PASIC_TRY(Value addr, arg(0, 0));
        PASIC_TRY(Value value, arg(1, 0));
        l.emit_call_void(RuntimeFn::Poke, {std::move(addr), std::move(value)}, s.loc);
    } else if (kw == "PLAY") {
        if (s.args.size() != 1 || !s.args[0]) return make_error(s.loc, "PLAY expects a music string");
        PASIC_TRY(Value music, l.expression(*s.args[0]));
        if (music.type != Type::String) return make_error(s.args[0]->loc, "type mismatch");
        l.emit_call_void(RuntimeFn::Play, {std::move(music)}, s.loc);
    } else if (kw == "SOUND") {
        if (s.args.size() != 2 || !s.args[0] || !s.args[1]) {
            return make_error(s.loc, "SOUND expects a frequency and a duration");
        }
        PASIC_TRY(Value freq, l.expression_as(*s.args[0], Type::Double));
        PASIC_TRY(Value ticks, l.expression_as(*s.args[1], Type::Double));
        l.emit_call_void(RuntimeFn::Sound, {std::move(freq), std::move(ticks)}, s.loc);
    } else if (kw == "DEF SEG") {
        PASIC_TRY(Value seg, arg(0, -1));
        l.emit_call_void(RuntimeFn::DefSeg, {std::move(seg)}, s.loc);
    } else {
        return make_error(s.loc, std::format("{} is not supported by the compiler yet", kw));
    }
    return {};
}

}  // namespace

void register_core_lowerings(Lowerer& l) {
    add_nothing<RemStmt>(l);
    add_nothing<DataStmt>(l);
    add_nothing<DeclareStmt>(l);
    add_nothing<DefTypeStmt>(l);
    add_nothing<OptionBaseStmt>(l);
    add_nothing<OptionTypesStmt>(l);
    add_nothing<TypeStmt>(l);
    add<LabelStmt>(l, lower_label);
    l.register_statement(typeid(GraphicsStmt), [](Lowerer& low, const Statement& s) {
        return low.graphics_statement(static_cast<const GraphicsStmt&>(s));
    });
    add<AssignStmt>(l, lower_assign);
    add<CallStmt>(l, lower_call);
    add<PrintStmt>(l, lower_print);
    add<WriteStmt>(l, lower_write);
    add<InputStmt>(l, lower_input);
    add<EndStmt>(l, lower_end);
    add<GotoStmt>(l, lower_goto);
    add<ReturnStmt>(l, lower_return);
    add<OnGotoStmt>(l, lower_on_goto);
    add<IfStmt>(l, lower_if);
    add<SelectStmt>(l, lower_select);
    add<ForStmt>(l, lower_for);
    add<ForEachStmt>(l, lower_foreach);
    add<WhileStmt>(l, lower_while);
    add<DoStmt>(l, lower_do);
    add<ExitStmt>(l, lower_exit);
    add<ConstStmt>(l, lower_const);
    add<DimStmt>(l, lower_dim);
    add<ScopeStmt>(l, lower_scope);
    add<ProcedureStmt>(l, lower_procedure_def);
    add<PhpCallStmt>(l, lower_php_call);
    add<LoadStmt>(l, lower_load);
    add<ReadStmt>(l, lower_read);
    add<RestoreStmt>(l, lower_restore);
    add<SwapStmt>(l, lower_swap);
    add<OnErrorStmt>(l, lower_on_error);
    add<ResumeStmt>(l, lower_resume);
    add<ErrorStmt>(l, lower_error);
    add<RandomizeStmt>(l, lower_randomize);
    add<OpenStmt>(l, lower_open);
    add<CloseStmt>(l, lower_close);
    add<FieldStmt>(l, lower_field);
    add<RecordIoStmt>(l, lower_record_io);
    add<LsetStmt>(l, lower_lset);
    add<CommandStmt>(l, lower_command);
}

}  // namespace pasic::ir
