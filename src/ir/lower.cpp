module;

#include "common/macros.hpp"


module pasic.ir;

import std;

import :lower;

namespace pasic::ir {

using namespace pasic::ast;
using lexer::Suffix;

void register_core_lowerings(Lowerer& l);  // lower_statements.cpp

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

char type_char(Type t) {
    switch (t) {
        case Type::Integer: return '%';
        case Type::String: return '$';
        case Type::Double: return '#';
        case Type::Opaque: return '@';
        default: return 0;
    }
}

// Statements that declare rather than execute; they get no error-resume point.
bool is_declarative(const Statement& s) {
    return dynamic_cast<const LabelStmt*>(&s) || dynamic_cast<const RemStmt*>(&s) ||
           dynamic_cast<const DataStmt*>(&s) || dynamic_cast<const DeclareStmt*>(&s) ||
           dynamic_cast<const DefTypeStmt*>(&s) || dynamic_cast<const ConstStmt*>(&s) ||
           dynamic_cast<const TypeStmt*>(&s) || dynamic_cast<const ProcedureStmt*>(&s) ||
           dynamic_cast<const OptionBaseStmt*>(&s) || dynamic_cast<const ScopeStmt*>(&s) ||
           dynamic_cast<const OptionTypesStmt*>(&s);
}

// Calls `fn` for every statement list nested in `s`.
template <class Fn>
void for_each_body(const Statement& s, Fn&& fn) {
    if (auto* i = dynamic_cast<const IfStmt*>(&s)) {
        for (const auto& b : i->branches) fn(b.body);
        if (i->else_body) fn(*i->else_body);
    } else if (auto* sel = dynamic_cast<const SelectStmt*>(&s)) {
        for (const auto& c : sel->cases) fn(c.body);
    } else if (auto* f = dynamic_cast<const ForStmt*>(&s)) {
        fn(f->body);
    } else if (auto* fe = dynamic_cast<const ForEachStmt*>(&s)) {
        fn(fe->body);
    } else if (auto* w = dynamic_cast<const WhileStmt*>(&s)) {
        fn(w->body);
    } else if (auto* d = dynamic_cast<const DoStmt*>(&s)) {
        fn(d->body);
    }
}

bool less_loc(const Diagnostic& a, const Diagnostic& b) {
    if (a.loc.file != b.loc.file) return a.loc.file < b.loc.file;
    return a.loc.line != b.loc.line ? a.loc.line < b.loc.line : a.loc.column < b.loc.column;
}

}  // namespace

Result<Type> type_of_suffix(Suffix suffix, SourceLocation loc) {
    switch (suffix) {
        case Suffix::String: return Type::String;
        case Suffix::Integer:
        case Suffix::Long: return Type::Integer;
        case Suffix::Double:
        case Suffix::Single:  // SINGLE is stored as double (DESIGN.md section 5)
        case Suffix::None: return Type::Double;
        case Suffix::Opaque: return Type::Opaque;
    }
    return make_error(loc, "invalid type suffix");
}

std::int64_t php_kind(Type t) {
    switch (t) {
        case Type::Integer: return 0;
        case Type::Double: return 1;
        case Type::String: return 2;
        default: return 3;
    }
}

Lowerer::Lowerer(LowerOptions options) : options_(std::move(options)) {
    register_core_lowerings(*this);
}

Lowerer::DefTypes& Lowerer::deftypes(std::uint32_t file) {
    while (deftypes_.size() <= file) {
        DefTypes d;
        d.type.fill(Type::Double);
        d.bytes.fill(4);  // QuickBASIC's default type is SINGLE
        deftypes_.push_back(d);
    }
    return deftypes_[file];
}

const Lowerer::DefTypes& Lowerer::deftypes(std::uint32_t file) const {
    static const DefTypes fallback = [] {
        DefTypes d;
        d.type.fill(Type::Double);
        d.bytes.fill(4);
        return d;
    }();
    return file < deftypes_.size() ? deftypes_[file] : fallback;
}

void Lowerer::register_statement(std::type_index type, StatementFn fn) { lowerings_[type] = std::move(fn); }

Result<void> Lowerer::require_console(SourceLocation loc, std::string_view what) const {
    if (options_.console) return {};
    return make_error(loc, std::format("{} needs the console capability (PHP CLI only, see pasic.console)",
                                       what));
}

Result<void> Lowerer::require_graphics(SourceLocation loc, std::string_view what) const {
    if (options_.graphics) return {};
    return make_error(loc, std::format("{} needs the graphics capability (the PHP gd extension)", what));
}

Result<void> Lowerer::require_screen(SourceLocation loc, std::string_view what) const {
    if (options_.console || options_.graphics) return {};
    return make_error(loc, std::format("{} needs the console capability (PHP CLI only, see pasic.console) "
                                       "or the graphics capability (the PHP gd extension)",
                                       what));
}

void Lowerer::report(Diagnostic d) {
    // The handler pass lowers module-level code a second time; report each
    // problem once.
    if (reported_.emplace((static_cast<std::uint64_t>(d.loc.file) << 40) | (std::uint64_t{d.loc.line} * 1000 + d.loc.column), d.message).second) {
        diagnostics_.push_back(std::move(d));
    }
}

// ------------------------------------------------------------- emission

void Lowerer::emit(Instr in) {
    if (in.loc.line == 0) in.loc = current_loc_;
    if (in_prologue_) {
        (to_static_prologue_ ? static_prologue_ : prologue_).push_back(std::move(in));
    } else {
        fn_.code.push_back(std::move(in));
    }
}

void Lowerer::place(std::uint32_t label) {
    Instr in(Op::Label);
    in.label = label;
    emit(std::move(in));
}

void Lowerer::jump(std::uint32_t label) {
    Instr in(Op::Jump);
    in.label = label;
    emit(std::move(in));
}

namespace {
// QuickBASIC built-ins that PASIC leaves out (DESIGN.md section 14.8), by
// upper-case name with suffix, and why. Without this they would be taken
// for implicit arrays or undefined SUBs.
struct Unsupported {
    std::string_view reason;
    bool without_parens = false;  // also a function without arguments (ERDEV)
};
const Unsupported* unsupported_builtin(std::string_view key) {
    static const std::map<std::string, Unsupported, std::less<>> table{
        {"INP", {"hardware ports"}},
        {"STICK", {"joystick"}},
        {"STRIG", {"joystick and event trapping"}},
        {"PEN", {"light pen and event trapping"}},
        {"ERDEV", {"DOS device errors", true}},
        {"ERDEV$", {"DOS device errors", true}},
        {"IOCTL", {"DOS devices"}},
        {"IOCTL$", {"DOS devices"}},
        {"SETMEM", {"DOS memory; PHP's memory_limit applies"}},
        {"SADD", {"memory addresses"}},
        {"UEVENT", {"event trapping"}},
        {"TIMER", {"event trapping; TIMER as a function works"}},
        {"KEY", {"keyboard event trapping"}},
        {"COM", {"serial ports and event trapping"}},
        {"INTERRUPT", {"memory and hardware access"}},
        {"INTERRUPTX", {"memory and hardware access"}},
        {"CALLS", {"calls into other languages"}},
    };
    auto it = table.find(key);
    return it == table.end() ? nullptr : &it->second;
}

std::string builtin_key(std::string_view name, Suffix suffix) {
    return to_upper(name) + std::string(lexer::suffix_text(suffix));
}

// Folds an operation on constants, as the backends would compute it. No
// value when it must run (it raises an error: overflow, division by zero)
// or is not a numeric operation.
std::optional<Value> fold(Op op, Type type, const Value& a, const Value& b) {
    auto numeric = [](const Value& v) { return v.kind == Value::Kind::Int || v.kind == Value::Kind::Double; };
    if (!numeric(a) || (!b.is_none() && !numeric(b))) return std::nullopt;
    auto d = [](const Value& v) { return v.kind == Value::Kind::Int ? static_cast<double>(v.int_value) : v.double_value; };
    auto finite = [](double x) -> std::optional<Value> {
        if (!std::isfinite(x)) return std::nullopt;
        return Value::of_double(x);
    };
    auto truth = [](bool t) { return Value::of_int(t ? -1 : 0); };
    bool ints = a.kind == Value::Kind::Int && (b.is_none() || b.kind == Value::Kind::Int);
    std::int64_t x = a.int_value, y = b.int_value, r = 0;
    switch (op) {
        case Op::Add:
        case Op::Sub:
        case Op::Mul:
            if (type == Type::Integer) {
                if (!ints) return std::nullopt;
                bool overflow = op == Op::Add ? __builtin_add_overflow(x, y, &r)
                              : op == Op::Sub ? __builtin_sub_overflow(x, y, &r)
                                              : __builtin_mul_overflow(x, y, &r);
                if (overflow) return std::nullopt;
                return Value::of_int(r);
            }
            return finite(op == Op::Add ? d(a) + d(b) : op == Op::Sub ? d(a) - d(b) : d(a) * d(b));
        case Op::Div:
            if (d(b) == 0.0) return std::nullopt;
            return finite(d(a) / d(b));
        case Op::Pow: return finite(std::pow(d(a), d(b)));
        case Op::IntDiv:
        case Op::Mod:
            if (!ints || y == 0 || (x == std::numeric_limits<std::int64_t>::min() && y == -1)) return std::nullopt;
            return Value::of_int(op == Op::IntDiv ? x / y : x % y);
        case Op::BitAnd: return ints ? std::optional(Value::of_int(x & y)) : std::nullopt;
        case Op::BitOr: return ints ? std::optional(Value::of_int(x | y)) : std::nullopt;
        case Op::BitXor: return ints ? std::optional(Value::of_int(x ^ y)) : std::nullopt;
        case Op::BitNot: return ints ? std::optional(Value::of_int(~x)) : std::nullopt;
        case Op::CmpEq: return truth(ints ? x == y : d(a) == d(b));
        case Op::CmpNe: return truth(ints ? x != y : d(a) != d(b));
        case Op::CmpLt: return truth(ints ? x < y : d(a) < d(b));
        case Op::CmpLe: return truth(ints ? x <= y : d(a) <= d(b));
        case Op::CmpGt: return truth(ints ? x > y : d(a) > d(b));
        case Op::CmpGe: return truth(ints ? x >= y : d(a) >= d(b));
        default: return std::nullopt;
    }
}
}  // namespace

Value Lowerer::emit_op(Op op, Type type, Value a, Value b, SourceLocation loc) {
    if (auto folded = fold(op, type, a, b)) return std::move(*folded);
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
    for (auto& a : args) in.args.push_back(Arg{std::move(a), std::nullopt});
    emit(std::move(in));
    return result;
}

void Lowerer::emit_call_void(RuntimeFn fn, std::vector<Value> args, SourceLocation loc) {
    Instr in(Op::Call, loc);
    in.fn = fn;
    for (auto& a : args) in.args.push_back(Arg{std::move(a), std::nullopt});
    emit(std::move(in));
}

Value Lowerer::emit_call_ref(RuntimeFn fn, Type type, std::vector<Arg> args, SourceLocation loc) {
    Value result = new_temp(type);
    Instr in(Op::Call, loc);
    in.result = result;
    in.fn = fn;
    in.args = std::move(args);
    emit(std::move(in));
    return result;
}

void Lowerer::emit_call_args(RuntimeFn fn, std::vector<Arg> args, SourceLocation loc) {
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

std::vector<std::uint32_t> Lowerer::active_iterators() const {
    std::vector<std::uint32_t> out;
    for (const auto& loop : loops_) {
        if (loop.iterator) out.push_back(*loop.iterator);
    }
    return out;
}

// Releases the iterators of loops_[from_loop..] (innermost first), before a
// jump out of them.
void Lowerer::release_iterators(std::size_t from_loop) {
    for (std::size_t i = loops_.size(); i-- > from_loop;) {
        if (!loops_[i].iterator) continue;
        Instr in(Op::IterEnd, current_loc_);
        in.a = Value::var(*loops_[i].iterator, Type::Opaque);
        in.b = Value::of_int(1);
        emit(std::move(in));
    }
}

Result<void> Lowerer::exit_loop(LoopKind kind, SourceLocation loc) {
    for (std::size_t i = loops_.size(); i-- > 0;) {
        if (loops_[i].kind != kind) continue;
        release_iterators(i + 1);  // the loop's own iterator is released at its exit label
        jump(loops_[i].exit);
        return {};
    }
    return make_error(loc, kind == LoopKind::For ? "EXIT FOR not within FOR" : "EXIT DO not within DO");
}

void Lowerer::goto_label(const LabelRef& target, SourceLocation loc) {
    std::uint32_t id = label_ref(target.name, target.loc);
    jump(id);
    note_jump(fn_.code.size() - 1, std::nullopt, id, false, loc);
}

void Lowerer::note_jump(std::size_t instr, std::optional<std::size_t> case_index, std::uint32_t label, bool gosub,
                        SourceLocation loc) {
    if (gosub && !active_iterators().empty()) fn_.gosub_in_iteration = true;
    pending_jumps_.push_back(PendingJump{instr, case_index, label, gosub, active_iterators(), loc});
}

// Jumps between FOREACH loops over PHP values: leaving one releases its
// iterator (code inserted before the jump, or a trampoline for ON GOTO
// cases); entering one would use an iterator that was never started.
Result<void> Lowerer::resolve_jumps() {
    std::map<std::size_t, std::vector<Instr>> before;
    std::map<std::size_t, std::vector<Instr>> after;
    for (const auto& pj : pending_jumps_) {
        auto it = label_iterators_.find(pj.label);
        if (it == label_iterators_.end()) continue;  // undefined label: reported elsewhere
        const std::vector<std::uint32_t>& target = it->second;
        std::size_t common = 0;
        while (common < pj.iterators.size() && common < target.size() && pj.iterators[common] == target[common]) {
            ++common;
        }
        if (common < target.size()) {
            report(Diagnostic{pj.loc, std::format("{} into a FOREACH loop over a PHP value is not allowed",
                                                  pj.gosub ? "GOSUB" : "GOTO")});
            continue;
        }
        if (pj.gosub || common == pj.iterators.size()) continue;
        std::vector<Instr> frees;
        for (std::size_t i = pj.iterators.size(); i-- > common;) {
            Instr in(Op::IterEnd, pj.loc);
            in.a = Value::var(pj.iterators[i], Type::Opaque);
            in.b = Value::of_int(1);
            frees.push_back(std::move(in));
        }
        if (!pj.case_index) {
            auto& list = before[pj.instr];
            for (auto& f : frees) list.push_back(std::move(f));
            continue;
        }
        std::uint32_t trampoline = new_label();
        auto& list = after[pj.instr];
        Instr label(Op::Label, pj.loc);
        label.label = trampoline;
        list.push_back(std::move(label));
        for (auto& f : frees) list.push_back(std::move(f));
        Instr j(Op::Jump, pj.loc);
        j.label = pj.label;
        list.push_back(std::move(j));
        fn_.code[pj.instr].cases[*pj.case_index].second = trampoline;
    }
    if (before.empty() && after.empty()) return {};
    std::vector<Instr> code;
    code.reserve(fn_.code.size());
    for (std::size_t i = 0; i < fn_.code.size(); ++i) {
        if (auto b = before.find(i); b != before.end()) {
            for (auto& in : b->second) code.push_back(std::move(in));
        }
        code.push_back(std::move(fn_.code[i]));
        if (auto a = after.find(i); a != after.end()) {
            for (auto& in : a->second) code.push_back(std::move(in));
        }
    }
    fn_.code = std::move(code);
    return {};
}

void Lowerer::remark() {
    if (!fn_.traps_errors || !current_stmt_) return;
    Instr in(Op::StmtMark);
    in.a = Value::of_int(*current_stmt_);
    emit(std::move(in));
}

// ------------------------------------------------- constants and labels

bool Lowerer::is_constant(std::string_view name) const {
    std::string key = to_upper(name);
    return constants_.contains(key) || module_constants_.contains(key) || php_constants_.contains(key) ||
           module_php_constants_.contains(key);
}

Result<void> Lowerer::define_php_constant(std::string_view name, Suffix suffix, const PhpNameExpr& php, SourceLocation loc) {
    if (php.has_parens) return make_error(php.loc, "CONST value must be a constant expression, not a PHP call");
    if (php.suffix != Suffix::None) {
        return make_error(php.loc, std::format("PHP constant \\{} takes no type suffix; give it to the CONST name", php.name));
    }
    // \Ns\Class::class is the class name, as written (PHP resolves it
    // without loading the class).
    if (auto sep = php.name.find("::"); sep != std::string_view::npos && iequals(php.name.substr(sep + 2), "class")) {
        if (suffix != Suffix::None && suffix != Suffix::String) {
            return make_error(php.loc, std::format("type mismatch: \\{} is a string", php.name));
        }
        return define_constant(name, suffix, Value::of_string(std::string(php.name.substr(0, sep))), loc);
    }
    // Constants fixed for the PHP build are folded, like PHP does itself.
    if (options_.php_constant) {
        if (auto c = options_.php_constant(php.name)) {
            Value v = std::visit(
                [](const auto& x) -> Value {
                    using T = std::decay_t<decltype(x)>;
                    if constexpr (std::is_same_v<T, std::int64_t>) return Value::of_int(x);
                    else if constexpr (std::is_same_v<T, double>) return Value::of_double(x);
                    else return Value::of_string(x);
                },
                c->value);
            if (suffix != Suffix::None) {
                PASIC_TRY(Type t, type_of_suffix(suffix, loc));
                if (t == Type::Opaque) {
                    return make_error(loc, std::format("CONST {} cannot be opaque ('@')", name));
                }
                if ((t == Type::String) != (v.type == Type::String)) {
                    return make_error(php.loc, std::format("type mismatch: \\{} is a {}", php.name,
                                                           v.type == Type::String ? "string" : "number"));
                }
            }
            return define_constant(name, suffix, std::move(v), loc);
        }
    }
    // Otherwise it is looked up when used; the name's suffix (or DEFtype)
    // gives its type.
    PASIC_TRY(TypeInfo t, type_of(name, suffix, loc));
    if (t.type == Type::Opaque) return make_error(loc, std::format("CONST {} cannot be opaque ('@')", name));
    std::string key = to_upper(name);
    auto& table = mode_ == Mode::Procedure ? php_constants_ : module_php_constants_;
    if (table.contains(key) || is_constant(name)) return make_error(loc, std::format("duplicate constant {}", name));
    table.emplace(std::move(key), PhpConstant{std::string(php.name), t.type});
    return {};
}

Result<void> Lowerer::define_constant(std::string_view name, Suffix suffix, Value value, SourceLocation loc) {
    std::string key = to_upper(name);
    auto& table = mode_ == Mode::Procedure ? constants_ : module_constants_;
    if (table.contains(key) || php_constants_.contains(key) || module_php_constants_.contains(key)) {
        return make_error(loc, std::format("duplicate constant {}", name));
    }
    if (suffix != Suffix::None) {
        PASIC_TRY(Type type, type_of_suffix(suffix, loc));
        PASIC_TRY(value, convert(std::move(value), type, loc));
    }
    table.emplace(std::move(key), std::move(value));
    return {};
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
    label_iterators_[id] = active_iterators();
    return {};
}

Result<std::int64_t> Lowerer::data_index(const LabelRef& label) const {
    auto it = data_labels_.find(to_upper(label.name));
    if (it == data_labels_.end()) return make_error(label.loc, std::format("label not defined: {}", label.name));
    return it->second;
}

// ----------------------------------------------------------- pre-pass

Result<TypeInfo> Lowerer::type_ref(const TypeRef& ref) {
    std::string name = to_upper(ref.name);
    if (name == "INTEGER") return TypeInfo{Type::Integer};
    if (name == "LONG") return TypeInfo{Type::Integer, -1, 0, 4};
    if (name == "DOUBLE") return TypeInfo{Type::Double};
    if (name == "SINGLE") return TypeInfo{Type::Double, -1, 0, 4};
    if (name == "STRING") return TypeInfo{Type::String, -1, ref.string_length};
    auto it = record_index_.find(name);
    if (it == record_index_.end()) return make_error(ref.loc, std::format("type not defined: {}", ref.name));
    return TypeInfo{Type::Record, it->second};
}

std::string Lowerer::record_spec(const RecordType& r) const {
    // name=s20,name=i,name=d,name=(nested spec), with the PHP field names
    std::string spec;
    for (const auto& f : r.fields) {
        if (!spec.empty()) spec += ',';
        spec += f.php + "=";
        switch (f.type.type) {
            case Type::Integer: spec += 'i'; break;
            case Type::Double: spec += 'd'; break;
            case Type::String: spec += std::format("s{}", f.type.length); break;
            case Type::Record: spec += "(" + records_[static_cast<std::size_t>(f.type.record)].spec + ")"; break;
            default: break;
        }
    }
    return spec;
}

namespace {
// A BASIC name as a PHP identifier: '.' is not allowed there.
std::string php_identifier(std::string_view name) {
    std::string out(name);
    std::ranges::replace(out, '.', '_');
    return out;
}

// name:i2,name:i4,name:d4,name:d8,name:s20,name:@Nested (the class of a
// nested record without its namespace): what makes two TYPEs the same class.
std::string record_layout(const RecordType& r, const std::vector<RecordType>& records) {
    std::string layout;
    for (const auto& f : r.fields) {
        if (!layout.empty()) layout += ',';
        layout += f.php + ":";
        switch (f.type.type) {
            case Type::Integer: layout += f.type.bytes == 4 ? "i4" : "i2"; break;
            case Type::Double: layout += f.type.bytes == 4 ? "d4" : "d8"; break;
            case Type::String: layout += std::format("s{}", f.type.length); break;
            case Type::Record: layout += "@" + php_identifier(records[static_cast<std::size_t>(f.type.record)].name); break;
            default: break;
        }
    }
    return layout;
}
}  // namespace

Result<TypeInfo> Lowerer::type_of(std::string_view name, Suffix suffix, SourceLocation loc) const {
    if (suffix != Suffix::None) {
        PASIC_TRY(Type t, type_of_suffix(suffix, loc));
        return TypeInfo{t, -1, 0, suffix == Suffix::Long || suffix == Suffix::Single ? 4 : 0};
    }
    std::string key = to_upper(name);
    if (auto it = declared_.find(key); it != declared_.end()) return it->second;
    if (auto it = module_declared_.find(key); it != module_declared_.end()) {
        // In a procedure, a module-level declaration applies to shared names.
        if (mode_ != Mode::Procedure || shared_scalars_.contains(key) || local_shared_.contains(key)) {
            return it->second;
        }
    }
    char first = key.empty() ? 'A' : key[0];
    if (first < 'A' || first > 'Z') first = 'A';
    auto letter = static_cast<std::size_t>(first - 'A');
    const DefTypes& d = deftypes(loc.file);
    return TypeInfo{d.type[letter], -1, 0, d.bytes[letter]};
}

Result<void> Lowerer::collect(const StmtList& body, bool module_level) {
    std::vector<std::string> pending_labels;
    std::string proc_name;  // the procedure being walked
    std::function<void(const StmtList&, bool)> walk = [&](const StmtList& list, bool top) {
        for (const auto& s : list) {
            if (auto* d = dynamic_cast<const DefTypeStmt*>(s.get())) {
                std::string kw = to_upper(d->keyword);
                Type t = kw == "DEFINT" || kw == "DEFLNG" ? Type::Integer
                         : kw == "DEFSTR"                 ? Type::String
                                                          : Type::Double;
                int bytes = kw == "DEFLNG" || kw == "DEFSNG" ? 4 : 0;
                for (auto [from, to] : d->ranges) {
                    for (char c = from; c <= to; ++c) {
                        deftypes(d->loc.file).type[static_cast<std::size_t>(c - 'A')] = t;
                        deftypes(d->loc.file).bytes[static_cast<std::size_t>(c - 'A')] = bytes;
                    }
                }
            } else if (auto* ot = dynamic_cast<const OptionTypesStmt*>(s.get())) {
                // For the whole file, wherever it is.
                if (ot->qb) {
                    qb_files_.insert(ot->loc.file);
                } else {
                    qb_files_.erase(ot->loc.file);
                }
            } else if (auto* o = dynamic_cast<const OptionBaseStmt*>(s.get())) {
                option_base_ = o->base;
            } else if (auto* t = dynamic_cast<const TypeStmt*>(s.get())) {
                std::string name = to_upper(t->name);
                if (record_index_.contains(name)) {
                    report(Diagnostic{t->loc, std::format("duplicate type {}", t->name)});
                    continue;
                }
                RecordType rec{std::string(t->name), "pasic\\" + php_identifier(t->name), {}, {}, {}, t->loc};
                for (const auto& f : t->fields) {
                    auto ft = type_ref(f.type);
                    if (!ft) {
                        report(ft.error());
                        continue;
                    }
                    if (ft->type == Type::String && ft->length == 0) {
                        report(Diagnostic{f.loc, "record fields of type STRING need a length: STRING * n"});
                        continue;
                    }
                    std::string upper = to_upper(f.name);
                    std::string php = php_identifier(f.name);
                    if (std::ranges::any_of(rec.fields, [&](const RecordField& o) { return o.name == upper; })) {
                        report(Diagnostic{f.loc, std::format("duplicate field {} in TYPE {}", f.name, t->name)});
                        continue;
                    }
                    if (std::ranges::any_of(rec.fields, [&](const RecordField& o) { return iequals(o.php, php); })) {
                        report(Diagnostic{f.loc, std::format("field {} of TYPE {} is {} in PHP, as another field is", f.name, t->name, php)});
                        continue;
                    }
                    rec.fields.push_back(RecordField{std::move(upper), std::move(php), *ft});
                }
                rec.spec = record_spec(rec);
                rec.layout = record_layout(rec, records_);
                record_index_.emplace(name, static_cast<int>(records_.size()));
                records_.push_back(std::move(rec));
            } else if (auto* l = dynamic_cast<const LabelStmt*>(s.get())) {
                if (module_level) pending_labels.push_back(to_upper(l->name));
            } else if (auto* d = dynamic_cast<const DataStmt*>(s.get())) {
                for (const auto& label : pending_labels) data_labels_.emplace(label, data_count_);
                pending_labels.clear();
                for (const auto& item : d->items) {
                    data_ += item.quoted ? 'S' : 'U';
                    data_ += item.text;
                    data_ += '\0';
                    ++data_count_;
                }
            } else if (auto* oe = dynamic_cast<const OnErrorStmt*>(s.get())) {
                // Inside a procedure, ON LOCAL ERROR and ON ERROR RESUME NEXT
                // are the procedure's own; everything else is the module's.
                if (!proc_name.empty() && (oe->local || oe->resume_next)) {
                    local_error_procs_.insert(proc_name);
                } else {
                    uses_on_error_ = true;
                }
            } else if (auto* c = dynamic_cast<const CommandStmt*>(s.get()); c && c->keyword == "TRON") {
                uses_tron_ = true;
            } else if (auto* p = dynamic_cast<const ProcedureStmt*>(s.get())) {
                proc_name = to_upper(p->name);
                walk(p->body, false);
                proc_name.clear();
            }
            for_each_body(*s, [&](const StmtList& b) { walk(b, top); });
        }
    };
    walk(body, true);
    for (const auto& label : pending_labels) data_labels_.emplace(label, data_count_);
    return {};
}

// ------------------------------------------------------------- names

std::string Lowerer::scalar_key(std::string_view name, const TypeInfo& t) const {
    std::string key = to_upper(name);
    if (char c = type_char(t.type)) key += c;
    return key;
}

std::string Lowerer::array_key(std::string_view name, const TypeInfo& t) const { return scalar_key(name, t) + "()"; }

Value Lowerer::variable_by_key(const std::string& key, Type type, Type element) {
    auto it = var_index_.find(key);
    if (it != var_index_.end()) return Value::var(it->second, type);
    bool global = mode_ != Mode::Procedure;
    if (mode_ == Mode::Procedure) {
        global = shared_arrays_.contains(key) || shared_scalars_.contains(key) || local_shared_.contains(key);
        // DEF FN: everything but the parameters (found above) is the module's.
        if (def_fn_ && !local_static_.contains(key)) global = true;
    }
    bool is_static = mode_ == Mode::Procedure && !global && (static_procedure_ || local_static_.contains(key));
    auto index = static_cast<std::uint32_t>(fn_.vars.size());
    fn_.vars.push_back(Variable{key, type, false, global, element, is_static});
    var_index_.emplace(key, index);
    return Value::var(index, type);
}

Value Lowerer::hidden_variable(Type type, std::string_view purpose) {
    auto index = static_cast<std::uint32_t>(fn_.vars.size());
    fn_.vars.push_back({std::format(".{}{}", purpose, index), type, true, false, Type::Integer});
    return Value::var(index, type);
}

Value Lowerer::keep(Value v, std::string_view purpose) {
    if (v.is_constant() || v.kind == Value::Kind::Var) return v;
    Value var = hidden_variable(v.type, purpose);
    Instr in(Op::Assign);
    in.result = var;
    in.a = std::move(v);
    emit(std::move(in));
    return var;
}

Result<LValue> Lowerer::scalar_variable(std::string_view name, Suffix suffix, SourceLocation loc) {
    // `rec.Field` lexes as one dotted name; split it if `rec` is a record.
    if (std::size_t dot = name.find('.'); dot != std::string_view::npos && dot > 0) {
        std::string_view base = name.substr(0, dot);
        auto bt = type_of(base, Suffix::None, loc);
        if (bt && bt->type == Type::Record) {
            PASIC_TRY(LValue lv, scalar_variable(base, Suffix::None, loc));
            std::string_view rest = name.substr(dot + 1);
            while (!rest.empty()) {
                std::size_t next = rest.find('.');
                std::string field = to_upper(rest.substr(0, next));
                if (lv.type.type != Type::Record) return make_error(loc, std::format("{} is not a record", name));
                const RecordType& rec = records_[static_cast<std::size_t>(lv.type.record)];
                auto f = std::ranges::find_if(rec.fields, [&](const RecordField& rf) { return rf.name == field; });
                if (f == rec.fields.end()) {
                    return make_error(loc, std::format("{} has no field {}", rec.name, rest.substr(0, next)));
                }
                lv.place.path.push_back(Value::of_string(f->php));
                lv.type = f->type;
                rest = next == std::string_view::npos ? std::string_view{} : rest.substr(next + 1);
            }
            if (suffix != Suffix::None) {
                PASIC_TRY(Type st, type_of_suffix(suffix, loc));
                if (st != lv.type.type) return type_mismatch(loc);
            }
            return lv;
        }
    }
    PASIC_TRY(TypeInfo t, type_of(name, suffix, loc));
    std::string key = scalar_key(name, t);
    Value var = variable_by_key(key, t.type);
    if (auto it = fixed_length_.find(key); it != fixed_length_.end()) t.length = it->second;
    return LValue{Place{var, {}}, t};
}

std::optional<Lowerer::ArrayInfo> Lowerer::find_array(const std::string& key) const {
    if (auto it = arrays_.find(key); it != arrays_.end()) return it->second;
    if (auto it = shared_arrays_.find(key); it != shared_arrays_.end()) return it->second;
    if (mode_ == Mode::Procedure && (local_shared_.contains(key) || def_fn_)) {
        if (auto it = module_arrays_.find(key); it != module_arrays_.end()) return it->second;
    }
    return std::nullopt;
}

Result<LValue> Lowerer::array_variable(std::string_view name, Suffix suffix, SourceLocation loc, int dims) {
    // An unsuffixed array declared AS type is found by name.
    TypeInfo elem;
    bool found = false;
    {
        std::string upper = to_upper(name);
        if (suffix == Suffix::None) {
            if (auto it = declared_.find(upper + "()"); it != declared_.end()) {
                elem = it->second;
                found = true;
            } else if (auto it2 = module_declared_.find(upper + "()");
                       it2 != module_declared_.end() && (mode_ != Mode::Procedure || shared_arrays_.contains(array_key(name, it2->second)))) {
                elem = it2->second;
                found = true;
            }
        }
        if (!found) {
            PASIC_TRY(elem, type_of(name, suffix, loc));
        }
    }
    std::string key = array_key(name, elem);
    auto info = find_array(key);
    if (!info) {
        if (dims < 0) return make_error(loc, std::format("array not defined: {}()", name));
        // Implicit array: QuickBASIC dimensions it with upper bound 10.
        ArrayInfo implicit{elem, dims};
        arrays_.emplace(key, implicit);
        info = implicit;
        Value var = variable_by_key(key, Type::Array, elem.type);
        if (mode_ != Mode::Handler) {
            bool saved = in_prologue_;
            in_prologue_ = true;
            to_static_prologue_ = fn_.vars[var.index].is_static;
            PASIC_TRY(Value def, default_value(elem, loc));
            std::vector<Value> args{std::move(def)};
            for (int d = 0; d < dims; ++d) {
                args.push_back(Value::of_int(option_base_));
                args.push_back(Value::of_int(10));
            }
            Value arr = emit_call(RuntimeFn::Dim, Type::Array, std::move(args), loc);
            Instr in(Op::Assign, loc);
            in.result = var;
            in.a = std::move(arr);
            emit(std::move(in));
            in_prologue_ = saved;
            to_static_prologue_ = false;
        }
    }
    Value var = variable_by_key(key, Type::Array, info->element.type);
    if (dims >= 0 && info->dims >= 0 && dims != info->dims) {
        return make_error(loc, std::format("wrong number of dimensions for {}()", name));
    }
    return LValue{Place{var, {}}, info->element};
}

Result<LValue> Lowerer::array_element(const NameExpr& n) {
    PASIC_TRY(LValue arr, array_variable(n.name, n.suffix, n.loc, static_cast<int>(n.args.size())));
    std::vector<Value> args{arr.place.base};
    for (const auto& a : n.args) {
        PASIC_TRY(Value v, expression(*a));
        if (v.type == Type::String) return type_mismatch(a->loc);
        PASIC_TRY(v, to_integer(std::move(v), a->loc));
        args.push_back(std::move(v));
    }
    Value key = emit_call(RuntimeFn::Index, Type::Integer, std::move(args), n.loc);
    arr.place.path.push_back(std::move(key));
    return arr;
}

Result<Value> Lowerer::default_value(const TypeInfo& t, SourceLocation loc) {
    switch (t.type) {
        case Type::Integer: return Value::of_int(0);
        case Type::Double: return Value::of_double(0.0);
        case Type::String: return Value::of_string(std::string(static_cast<std::size_t>(t.length), '\0'));
        case Type::Record: {
            const RecordType& rec = records_[static_cast<std::size_t>(t.record)];
            return emit_call(RuntimeFn::RecordNew, Type::Record, {Value::of_string(rec.spec), Value::of_string(rec.php)}, loc);
        }
        case Type::Opaque: return Value::null();
        default: return make_error(loc, "internal error: no default value");
    }
}

const Lowerer::ProcInfo* Lowerer::find_procedure(std::string_view name) const {
    auto it = procedures_.find(to_upper(name));
    return it == procedures_.end() ? nullptr : &it->second;
}

Result<LValue> Lowerer::lvalue(const Expression& e) {
    if (auto* n = dynamic_cast<const NameExpr*>(&e)) {
        if (!n->has_parens) {
            if (is_constant(n->name)) return make_error(n->loc, std::format("cannot assign to constant {}", n->name));
            if (n->suffix == Suffix::String && (iequals(n->name, "DATE") || iequals(n->name, "TIME"))) {
                return make_error(n->loc, std::format("{}$ = is not supported in PASIC (setting the system clock)",
                                                      to_upper(n->name)));
            }
            // Inside a FUNCTION, its name is the return value.
            if (mode_ == Mode::Procedure && proc_ && proc_->is_function && iequals(n->name, proc_->name) &&
                fn_.result_var) {
                if (n->suffix != Suffix::None) {
                    PASIC_TRY(Type st, type_of_suffix(n->suffix, n->loc));
                    if (st != proc_->result.type) return type_mismatch(n->loc);
                }
                return LValue{Place{Value::var(*fn_.result_var, proc_->result.type), {}}, proc_->result};
            }
            return scalar_variable(n->name, n->suffix, n->loc);
        }
        if (n->args.empty()) return make_error(n->loc, std::format("expected subscripts for array {}", n->name));
        if (const ProcInfo* p = find_procedure(n->name); p && p->is_function) {
            return make_error(n->loc, std::format("cannot assign to FUNCTION {}", n->name));
        }
        return array_element(*n);
    }
    if (auto* m = dynamic_cast<const MemberExpr*>(&e)) {
        PASIC_TRY(LValue lv, lvalue(*m->base));
        // `a(1).inner.field` has the field `inner.field`: one step per dot.
        std::string_view rest = m->field;
        while (true) {
            std::size_t dot = rest.find('.');
            std::string_view part = rest.substr(0, dot);
            if (lv.type.type != Type::Record) return make_error(m->loc, "'.' requires a record");
            const RecordType& rec = records_[static_cast<std::size_t>(lv.type.record)];
            std::string field = to_upper(part);
            auto f = std::ranges::find_if(rec.fields, [&](const RecordField& rf) { return rf.name == field; });
            if (f == rec.fields.end()) return make_error(m->loc, std::format("{} has no field {}", rec.name, part));
            lv.place.path.push_back(Value::of_string(f->php));
            lv.type = f->type;
            if (dot == std::string_view::npos) break;
            rest = rest.substr(dot + 1);
        }
        if (m->suffix != Suffix::None) {
            PASIC_TRY(Type st, type_of_suffix(m->suffix, m->loc));
            if (st != lv.type.type) return type_mismatch(m->loc);
        }
        return lv;
    }
    if (dynamic_cast<const ParenExpr*>(&e)) return make_error(e.loc, "expected a variable");
    return make_error(e.loc, "expected a variable");
}

std::uint8_t Lowerer::width_of(const TypeInfo& t) {
    if (t.type == Type::Integer) return t.bytes == 4 ? 32 : 16;
    if (t.type == Type::Double) return t.bytes == 4 ? 32 : 0;
    return 0;
}

Result<Value> Lowerer::narrow(Value v, std::uint8_t width, SourceLocation loc) {
    if (v.type == Type::Integer) {
        if (width == 0) {
            v.width = 0;
            return v;
        }
        if (v.kind == Value::Kind::Int) {
            std::int64_t limit = width == 16 ? 32767 : 2147483647;
            if (v.int_value > limit || v.int_value < -limit - 1) return make_error(loc, "overflow");
        } else {
            v = emit_call(RuntimeFn::NarrowInt, Type::Integer, {std::move(v), Value::of_int(width)}, loc);
        }
        v.width = width;
        return v;
    }
    if (v.type == Type::Double) {
        bool single = width == 32;
        if (v.kind == Value::Kind::Double) {
            double d = v.double_value;
            if (!std::isfinite(d) || (single && std::fabs(d) > static_cast<double>(std::numeric_limits<float>::max()))) {
                return make_error(loc, "overflow");
            }
            if (single) v.double_value = static_cast<double>(static_cast<float>(d));
        } else {
            v = emit_call(RuntimeFn::NarrowFloat, Type::Double, {std::move(v), Value::of_int(single ? 1 : 0)}, loc);
        }
        v.width = single ? 32 : 0;
        return v;
    }
    return v;
}

Value Lowerer::load(const LValue& lv, SourceLocation loc) {
    std::uint8_t width = qb_types() ? width_of(lv.type) : 0;
    if (lv.place.path.empty()) {
        Value v = lv.place.base.kind == Value::Kind::Var ? Value::var(lv.place.base.index, lv.type.type) : lv.place.base;
        v.width = width;
        return v;
    }
    Value result = new_temp(lv.type.type);
    Instr in(Op::Load, loc);
    in.result = result;
    in.place = lv.place;
    emit(std::move(in));
    result.width = width;
    return result;
}

Result<void> Lowerer::store(const LValue& lv, Value v, SourceLocation loc) {
    if (lv.type.type == Type::Record) {
        // Assigning a record copies the fields; the target's storage (on
        // Zend, its object) stays. An opaque value must be a record object
        // of the same class (designs/RECORDCLASSES.md).
        Arg target{{}, lv.place, true};
        if (v.type == Type::Record) {
            emit_call_args(RuntimeFn::RecordAssign, {std::move(target), Arg{std::move(v)}}, loc);
            return {};
        }
        if (v.type == Type::Opaque) {
            const RecordType& rec = records_[static_cast<std::size_t>(lv.type.record)];
            emit_call_args(RuntimeFn::RecordFromPhp, {std::move(target), Arg{std::move(v)}, Arg{Value::of_string(rec.php)}}, loc);
            return {};
        }
        return type_mismatch(loc);
    }
    bool was_integer = v.type == Type::Integer;
    std::uint8_t from = v.width;
    PASIC_TRY(v, convert(std::move(v), lv.type.type, loc));
    if (qb_types() && (lv.type.type == Type::Integer || lv.type.type == Type::Double)) {
        // QuickBASIC's sizes: error 6 when the value does not fit, SINGLEs
        // rounded; not needed for a value known to fit.
        std::uint8_t to = width_of(lv.type);
        bool fits = lv.type.type == Type::Integer ? (was_integer && from != 0 && from <= to)
                                                  : (to == 0 || (was_integer ? from == 16 : from == 32));
        if (!fits) {
            PASIC_TRY(v, narrow(std::move(v), to, loc));
        }
    }
    if (lv.type.type == Type::String && lv.type.length > 0) {
        if (v.kind == Value::Kind::String) {
            v.string_value.resize(static_cast<std::size_t>(lv.type.length), ' ');
        } else {
            v = emit_call(RuntimeFn::FixStr, Type::String, {std::move(v), Value::of_int(lv.type.length)}, loc);
        }
    }
    if (lv.place.path.empty()) {
        Instr in(Op::Assign, loc);
        in.result = lv.place.base;
        in.result.type = lv.type.type;
        in.a = std::move(v);
        emit(std::move(in));
    } else {
        Instr in(Op::Store, loc);
        in.place = lv.place;
        in.a = std::move(v);
        emit(std::move(in));
    }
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
        default: return type_mismatch(loc);
    }
}

Result<Value> Lowerer::convert(Value v, Type target, SourceLocation loc) {
    if (v.type == target) return v;
    // Opaque values convert by the PHP call result rules at run time; any
    // scalar can be stored in an opaque variable.
    if (v.type == Type::Opaque && (is_numeric(target) || target == Type::String)) {
        return emit_call(RuntimeFn::FromPhp, target, {std::move(v), Value::of_int(php_kind(target))}, loc);
    }
    if (target == Type::Opaque) {
        if (v.type == Type::Bool) v = emit_op(Op::BoolToInt, Type::Integer, std::move(v), {}, loc);
        if (v.type == Type::Integer || v.type == Type::Double || v.type == Type::String) {
            v.type = Type::Opaque;
            return v;
        }
        // A record in an opaque variable is a copy, as any assignment.
        if (v.type == Type::Record) return emit_call(RuntimeFn::RecordToPhp, Type::Opaque, {std::move(v)}, loc);
        return type_mismatch(loc);
    }
    if (target == Type::String || v.type == Type::String) return type_mismatch(loc);
    if (!is_numeric(v.type) || !is_numeric(target)) return type_mismatch(loc);
    if (target == Type::Integer) return to_integer(std::move(v), loc);
    // target is Double
    if (v.type == Type::Bool) {
        v = emit_op(Op::BoolToInt, Type::Integer, std::move(v), {}, loc);
    }
    if (v.kind == Value::Kind::Int) return Value::of_double(static_cast<double>(v.int_value));
    return emit_op(Op::ToDouble, Type::Double, std::move(v), {}, loc);
}

Result<Value> Lowerer::expression_as(const Expression& e, Type t) {
    PASIC_TRY(Value v, expression(e));
    return convert(std::move(v), t, e.loc);
}

// --------------------------------------------------------- expressions

Result<Value> Lowerer::expression(const Expression& e) {
    if (auto* n = dynamic_cast<const NumberLiteral*>(&e)) {
        if (qb_types()) return qb_literal(*n);
        if (n->is_float) return Value::of_double(n->float_value);
        if (n->suffix == Suffix::Double || n->suffix == Suffix::Single) {
            return Value::of_double(static_cast<double>(n->int_value));
        }
        return Value::of_int(n->int_value);
    }
    if (auto* s = dynamic_cast<const StringLiteral*>(&e)) return Value::of_string(std::string(s->value));
    if (auto* p = dynamic_cast<const ParenExpr*>(&e)) return expression(*p->inner);
    if (auto* n = dynamic_cast<const NameExpr*>(&e)) return name_expression(*n);
    if (auto* m = dynamic_cast<const MemberExpr*>(&e)) {
        PASIC_TRY(LValue lv, lvalue(*m));
        return load(lv, m->loc);
    }
    if (auto* u = dynamic_cast<const UnaryExpr*>(&e)) return unary(*u);
    if (auto* b = dynamic_cast<const BinaryExpr*>(&e)) return binary(*b);
    if (auto* p = dynamic_cast<const PhpNameExpr*>(&e)) return php_call(*p, true);
    return make_error(e.loc, "expression not supported by the compiler yet");
}

// A literal with QuickBASIC's types: integers are INTEGER or LONG by size
// (hexadecimal and octal ones as 16- or 32-bit patterns, &HFFFF = -1),
// floating-point literals SINGLE unless they have more than 7 digits, a D
// exponent, or #.
Result<Value> Lowerer::qb_literal(const NumberLiteral& n) {
    auto single_literal = [&]() {
        if (n.suffix == Suffix::Double) return false;
        if (n.suffix == Suffix::Single) return true;
        int digits = 0;
        bool leading = true;
        for (char c : n.text) {
            if (c == 'e' || c == 'E') break;
            if (c == 'd' || c == 'D') return false;
            if (c >= '0' && c <= '9') {
                if (c != '0') leading = false;
                if (!leading) ++digits;
            }
        }
        return digits <= 7;
    };
    if (n.is_float || n.suffix == Suffix::Double || n.suffix == Suffix::Single) {
        double d = n.is_float ? n.float_value : static_cast<double>(n.int_value);
        return narrow(Value::of_double(d), single_literal() ? 32 : 0, n.loc);
    }
    std::int64_t v = n.int_value;
    bool pattern = !n.text.empty() && n.text[0] == '&';
    if (pattern && n.suffix != Suffix::Long && v >= 0 && v <= 0xFFFF) {
        return narrow(Value::of_int(static_cast<std::int16_t>(static_cast<std::uint16_t>(v))), 16, n.loc);
    }
    if (pattern && v >= 0 && v <= 0xFFFFFFFFLL) {
        return narrow(Value::of_int(static_cast<std::int32_t>(static_cast<std::uint32_t>(v))), 32, n.loc);
    }
    if (n.suffix == Suffix::Integer) return narrow(Value::of_int(v), 16, n.loc);
    if (n.suffix == Suffix::Long) return narrow(Value::of_int(v), 32, n.loc);
    Value out = Value::of_int(v);
    out.width = v >= -32768 && v <= 32767 ? 16 : v >= -2147483648LL && v <= 2147483647LL ? 32 : 0;
    return out;
}

// \NAME%(args): a PHP function call (DESIGN.md section 8).
Result<Value> Lowerer::php_call(const PhpNameExpr& p, bool want_result) {
    if (want_result && !p.has_parens) {
        return make_error(p.loc, std::format("PHP constant \\{} must be imported with CONST", p.name));
    }
    Type result_type = Type::Opaque;
    if (want_result) {
        if (p.suffix == Suffix::None) {
            return make_error(p.loc, std::format("PHP call \\{} needs a type suffix for its result (%, &, !, #, $, or @)", p.name));
        }
        PASIC_TRY(result_type, type_of_suffix(p.suffix, p.loc));
    }
    PASIC_TRY(std::vector<Arg> args, php_args(p.args, 0));
    Instr call(Op::CallPhp, p.loc);
    call.a = Value::of_string(std::string(p.name));
    call.args = std::move(args);
    Value raw;
    if (want_result) {
        raw = new_temp(Type::Opaque);
        call.result = raw;
    }
    emit(std::move(call));
    if (!want_result || result_type == Type::Opaque) return raw;
    return emit_call(RuntimeFn::FromPhp, result_type, {std::move(raw), Value::of_int(php_kind(result_type))}, p.loc);
}

// Arguments of a PHP call (\NAME, METHOD, NEW) from list[from]: whole
// arrays as PasicArray sharing their storage, opaque variables by
// reference (PHP may write to them), other values by value.
Result<std::vector<Arg>> Lowerer::php_args(const ExprList& list, std::size_t from) {
    std::vector<Arg> args;
    for (std::size_t i = from; i < list.size(); ++i) {
        const auto& a = list[i];
        Arg arg;
        auto* n = dynamic_cast<const NameExpr*>(a.get());
        if (n && n->has_parens && n->args.empty() && !is_intrinsic(*n) && !find_procedure(n->name)) {
            // A whole array: passed as a PasicArray sharing its storage.
            PASIC_TRY(LValue arr, array_variable(n->name, n->suffix, n->loc, -1));
            Arg ref;
            ref.ref = arr.place;
            arg.value = emit_call_ref(RuntimeFn::ArrayObject, Type::Opaque,
                                      {std::move(ref), Arg{Value::of_int(arr.type.type == Type::Record ? 4 : php_kind(arr.type.type))},
                                       Arg{Value::of_int(arr.type.length)}},
                                      a->loc);
            args.push_back(std::move(arg));
            continue;
        }
        if (n && !n->has_parens && n->suffix == Suffix::Opaque && !is_constant(n->name) && !find_procedure(n->name)) {
            // An opaque variable: PHP may write to it (by-reference parameters).
            PASIC_TRY(LValue lv, lvalue(*a));
            arg.ref = lv.place;
            args.push_back(std::move(arg));
            continue;
        }
        PASIC_TRY(Value v, expression(*a));
        if (v.type == Type::Bool) v = emit_op(Op::BoolToInt, Type::Integer, std::move(v), {}, a->loc);
        // A record is passed as its object: PHP sees and changes the variable.
        if (v.type == Type::Array) return make_error(a->loc, "type mismatch");
        arg.value = std::move(v);
        args.push_back(std::move(arg));
    }
    return args;
}

// FOREACH [key, ...,] value IN source (designs/FOREACH.md). A whole
// array is walked in storage (row-major) order over a snapshot, with the
// subscripts as keys; an opaque value through PHP's iteration (arrays,
// Traversable objects), with one key.
Result<void> Lowerer::foreach(const ForEachStmt& s) {
    const Expression& src = *s.source;
    const std::size_t keys = s.targets.size() - 1;
    std::uint32_t top = new_label();
    std::uint32_t exit = new_label();
    // Storing an element into the variables is a statement of its own for
    // ON ERROR: RESUME NEXT after a failed conversion continues with the
    // next element (`next_element`), RESUME retries the conversion.
    std::uint32_t next_element = new_label();
    auto saved_stmt = current_stmt_;
    auto begin_element = [&] {
        if (!fn_.traps_errors) return;
        ResumePoint point{new_label(), next_element};
        auto id = static_cast<std::uint32_t>(fn_.resume_points.size());
        fn_.resume_points.push_back(point);
        place(point.start);
        current_stmt_ = id;
        remark();
    };
    auto end_element = [&] { current_stmt_ = saved_stmt; };
    auto* n = dynamic_cast<const NameExpr*>(&src);
    if (n && n->has_parens && n->args.empty() && !is_intrinsic(*n) && !find_procedure(n->name)) {
        PASIC_TRY(LValue arr, array_variable(n->name, n->suffix, n->loc, -1));
        auto info = find_array(array_key(n->name, arr.type));
        int dims = info ? info->dims : -1;
        if (keys > 0 && dims > 0 && keys != static_cast<std::size_t>(dims)) {
            return make_error(s.targets.front()->loc,
                              std::format("FOREACH has {} key variable{} for an array with {} dimension{}", keys,
                                          keys == 1 ? "" : "s", dims, dims == 1 ? "" : "s"));
        }
        // The loop walks a snapshot (copy on write): REDIM, ERASE, and
        // assignments in the body do not change the elements visited.
        Value snap = hidden_variable(Type::Array, "fe_array");
        fn_.vars[snap.index].element = arr.type.type;
        Instr copy(Op::Assign, s.loc);
        copy.result = snap;
        copy.a = arr.place.base;
        emit(std::move(copy));
        Value count = keep(emit_call(RuntimeFn::ArrayCount, Type::Integer,
                                     {snap, Value::of_int(static_cast<std::int64_t>(keys))}, s.loc),
                           "fe_count");
        Value key = hidden_variable(Type::Integer, "fe_key");
        Instr init(Op::Assign, s.loc);
        init.result = key;
        init.a = Value::of_int(1);
        emit(std::move(init));

        place(top);
        remark();
        Instr done(Op::JumpIfTrue, s.loc);
        done.a = emit_op(Op::CmpGt, Type::Bool, key, count, s.loc);
        done.label = exit;
        emit(std::move(done));
        begin_element();
        for (std::size_t d = 0; d < keys; ++d) {
            PASIC_TRY(LValue target, lvalue(*s.targets[d]));
            if (target.type.type != Type::Integer && target.type.type != Type::Double) {
                return make_error(s.targets[d]->loc, "type mismatch: the keys of an array are numeric subscripts");
            }
            Value sub = emit_call(RuntimeFn::ArraySubscript, Type::Integer,
                                  {snap, key, Value::of_int(static_cast<std::int64_t>(d + 1))}, s.loc);
            PASIC_CHECK(store(target, std::move(sub), s.loc));
        }
        PASIC_TRY(LValue target, lvalue(*s.targets.back()));
        if ((target.type.type == Type::Record || arr.type.type == Type::Record) && !(target.type == arr.type)) {
            return type_mismatch(s.targets.back()->loc);
        }
        Value element = load(LValue{Place{snap, {key}}, arr.type}, s.loc);
        PASIC_CHECK(store(target, std::move(element), s.loc));
        end_element();

        push_loop(LoopKind::For, exit);
        Result<void> body = statements(s.body);
        pop_loop();
        PASIC_CHECK(body);
        place(next_element);
        remark();
        Instr next(Op::Assign, s.loc);
        next.result = key;
        next.a = emit_op(Op::Add, Type::Integer, key, Value::of_int(1), s.loc);
        emit(std::move(next));
        jump(top);
        place(exit);
        Instr release(Op::Assign, s.loc);  // frees the snapshot
        release.result = snap;
        release.a = Value::null();
        emit(std::move(release));
        return {};
    }

    PASIC_TRY(Value source, expression(src));
    if (source.type != Type::Opaque) {
        return make_error(src.loc, "FOREACH needs an @ value or a whole array written name()");
    }
    if (keys > 1) return make_error(s.targets[1]->loc, "a PHP value has one key: FOREACH key, value IN source");
    // IterBegin/IterFetch/IterEnd: native FE_RESET/FE_FETCH/FE_FREE on Zend.
    Value it = hidden_variable(Type::Opaque, "fe_iter");
    Value value = hidden_variable(Type::Opaque, "fe_value");
    Value key = keys == 1 ? hidden_variable(Type::Opaque, "fe_key") : Value{};
    Instr open(Op::IterBegin, s.loc);
    open.result = it;
    open.a = std::move(source);
    open.label = exit;
    emit(std::move(open));

    place(top);
    remark();
    Instr fetch(Op::IterFetch, s.loc);
    fetch.a = it;
    fetch.result = value;
    fetch.b = key;
    fetch.label = exit;
    emit(std::move(fetch));
    begin_element();
    if (keys == 1) {
        PASIC_TRY(LValue target, lvalue(*s.targets[0]));
        PASIC_CHECK(store(target, key, s.loc));
    }
    PASIC_TRY(LValue target, lvalue(*s.targets.back()));
    PASIC_CHECK(store(target, value, s.loc));
    end_element();

    push_loop(LoopKind::For, exit, it.index);
    Result<void> body = statements(s.body);
    pop_loop();
    PASIC_CHECK(body);
    place(next_element);
    jump(top);
    place(exit);
    Instr release(Op::IterEnd, s.loc);
    release.a = it;
    emit(std::move(release));
    for (const Value& v : {value, key}) {  // drop the last element now
        if (v.is_none()) continue;
        Instr clear(Op::Assign, s.loc);
        clear.result = v;
        clear.a = Value::null();
        emit(std::move(clear));
    }
    return {};
}

// METHOD<suffix>(object, name, args...), the METHOD statement, and
// NEW@(class, args...) (designs/METHOD.md). The type of the first
// operand decides: an opaque value is the object of an instance method
// call, a string names the class of a static call.
Result<Value> Lowerer::php_object_call(bool is_new, const ExprList& list, Suffix suffix, bool want_result,
                                       SourceLocation loc) {
    Type result_type = Type::Opaque;
    if (is_new) {
        if (suffix != Suffix::None && suffix != Suffix::Opaque) {
            return make_error(loc, "NEW returns an object; use NEW@ and an @ variable");
        }
    } else if (want_result) {
        if (suffix == Suffix::None) {
            return make_error(loc, "METHOD needs a type suffix for its result (%, &, !, #, $, or @)");
        }
        PASIC_TRY(result_type, type_of_suffix(suffix, loc));
    }
    std::size_t operands = is_new ? 1 : 2;
    if (list.size() < operands || !list[0] || (!is_new && !list[1])) {
        return make_error(loc, is_new ? "NEW expects a class name and the constructor's arguments"
                                      : "METHOD expects an object or a class name, a method name, and the method's arguments");
    }
    for (std::size_t i = operands; i < list.size(); ++i) {
        if (!list[i]) return make_error(loc, std::format("{}: missing argument", is_new ? "NEW" : "METHOD"));
    }
    auto strip = [](Value& v) {  // "\Ns\Cls" names the same class as "Ns\Cls"
        if (v.kind == Value::Kind::String && v.string_value.starts_with('\\')) v.string_value.erase(0, 1);
    };
    PASIC_TRY(Value target, expression(*list[0]));
    if (is_new ? target.type != Type::String : target.type != Type::String && target.type != Type::Opaque) {
        return make_error(list[0]->loc, is_new ? "type mismatch: NEW expects a class name (a string)"
                                               : "type mismatch: METHOD expects an object (@) or a class name (a string)");
    }
    if (target.type == Type::String) {
        strip(target);
        if (target.kind == Value::Kind::String && target.string_value.empty()) {
            return make_error(list[0]->loc, "empty class name");
        }
    }
    Value method;
    if (!is_new) {
        PASIC_TRY(method, expression(*list[1]));
        if (method.type != Type::String) return make_error(list[1]->loc, "type mismatch: the method name must be a string");
        if (method.kind == Value::Kind::String && method.string_value.empty()) {
            return make_error(list[1]->loc, "empty method name");
        }
    }
    PASIC_TRY(std::vector<Arg> args, php_args(list, operands));
    Instr call(is_new ? Op::CallNew : Op::CallMethod, loc);
    call.a = std::move(target);
    call.b = std::move(method);
    call.args = std::move(args);
    Value raw;
    if (want_result || is_new) {
        raw = new_temp(Type::Opaque);
        call.result = raw;
    }
    emit(std::move(call));
    if (!want_result || result_type == Type::Opaque) return raw;
    return emit_call(RuntimeFn::FromPhp, result_type, {std::move(raw), Value::of_int(php_kind(result_type))}, loc);
}

Result<Value> Lowerer::name_expression(const NameExpr& n) {
    if (!n.has_parens) {
        std::string key = to_upper(n.name);
        const PhpConstant* pc = nullptr;
        if (auto it = php_constants_.find(key); it != php_constants_.end()) pc = &it->second;
        else if (auto it2 = module_php_constants_.find(key); it2 != module_php_constants_.end()) pc = &it2->second;
        if (pc) {
            return emit_call(RuntimeFn::PhpConstant, pc->type,
                             {Value::of_string(pc->name), Value::of_int(php_kind(pc->type))}, n.loc);
        }
        auto c = constants_.find(key);
        if (c == constants_.end()) c = module_constants_.find(key);
        if (c != constants_.end() && c != module_constants_.end()) {
            if (n.suffix != Suffix::None) {
                PASIC_TRY(Type type, type_of_suffix(n.suffix, n.loc));
                if (type != c->second.type) return type_mismatch(n.loc);
            }
            return c->second;
        }
        bool own_function = mode_ == Mode::Procedure && proc_ && proc_->is_function && iequals(n.name, proc_->name);
        if (!own_function) {
            if (const ProcInfo* p = find_procedure(n.name)) {
                if (!p->is_function) return make_error(n.loc, std::format("SUB {} cannot be used in an expression", n.name));
                return call_user(*p, {}, n.loc, true);
            }
            if (auto r = intrinsic(n)) return std::move(*r);
            const Unsupported* u = unsupported_builtin(builtin_key(n.name, n.suffix));
            if (u && u->without_parens) {
                return make_error(n.loc, std::format("{}{} is not supported in PASIC ({})", to_upper(n.name),
                                                     lexer::suffix_text(n.suffix), u->reason));
            }
        }
        PASIC_TRY(LValue lv, lvalue(n));
        return load(lv, n.loc);
    }
    if (const ProcInfo* p = find_procedure(n.name)) {
        if (!p->is_function) return make_error(n.loc, std::format("SUB {} cannot be used in an expression", n.name));
        return call_user(*p, n.args, n.loc, true);
    }
    if (auto r = intrinsic(n)) return std::move(*r);
    if (n.args.empty()) return make_error(n.loc, std::format("array {}() cannot be used in an expression", n.name));
    if (const Unsupported* u = unsupported_builtin(builtin_key(n.name, n.suffix))) {
        // Unless the program declared an array of that name.
        auto t = type_of(n.name, n.suffix, n.loc);
        if (!t || !find_array(array_key(n.name, *t))) {
            return make_error(n.loc, std::format("{}{} is not supported in PASIC ({})", to_upper(n.name),
                                                 lexer::suffix_text(n.suffix), u->reason));
        }
    }
    PASIC_TRY(LValue lv, array_element(n));
    return load(lv, n.loc);
}

Result<Value> Lowerer::unary(const UnaryExpr& e) {
    PASIC_TRY(Value v, expression(*e.operand));
    if (!is_numeric(v.type)) return type_mismatch(e.loc);
    switch (e.op) {
        case UnaryOp::Plus:
            return v;
        case UnaryOp::Negate: {
            if (v.type == Type::Bool) {
                PASIC_TRY(v, to_integer(std::move(v), e.loc));
            }
            std::uint8_t width = v.width;
            if (v.kind == Value::Kind::Int && v.int_value != std::numeric_limits<std::int64_t>::min()) {
                Value r = Value::of_int(-v.int_value);
                // QuickBASIC: -32768 is an INTEGER, -2147483648 a LONG.
                if (width) r.width = r.int_value >= -32768 && r.int_value <= 32767 ? 16 : 32;
                return r;
            }
            if (v.kind == Value::Kind::Double) {
                Value r = Value::of_double(-v.double_value);
                r.width = width;
                return r;
            }
            Value r = emit_op(Op::Neg, v.type, std::move(v), {}, e.loc);
            if (width && r.type == Type::Integer) return narrow(std::move(r), width, e.loc);
            r.width = width;
            return r;
        }
        case UnaryOp::Not: {
            std::uint8_t width = v.type == Type::Integer ? v.width : 0;
            PASIC_TRY(Value i, to_integer(std::move(v), e.loc));
            Value r = i.kind == Value::Kind::Int ? Value::of_int(~i.int_value)
                                                 : emit_op(Op::BitNot, Type::Integer, std::move(i), {}, e.loc);
            r.width = width;
            return r;
        }
    }
    return type_mismatch(e.loc);
}

Result<Value> Lowerer::comparison(BinaryOp op, Value a, Value b, SourceLocation loc) {
    if ((a.type == Type::String) != (b.type == Type::String)) return type_mismatch(loc);
    if (!is_numeric(a.type) && a.type != Type::String) return type_mismatch(loc);
    if (!is_numeric(b.type) && b.type != Type::String) return type_mismatch(loc);
    if (a.type == Type::String && a.kind == Value::Kind::String && b.kind == Value::Kind::String) {
        int c = a.string_value.compare(b.string_value);
        a = Value::of_int(c < 0 ? -1 : c > 0 ? 1 : 0);
        b = Value::of_int(0);
    } else if (a.type == Type::String) {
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
        if (a.kind == Value::Kind::String && b.kind == Value::Kind::String) {
            return Value::of_string(a.string_value + b.string_value);
        }
        return emit_op(Op::Concat, Type::String, std::move(a), std::move(b), loc);
    }
    if (!is_numeric(a.type) || !is_numeric(b.type)) return type_mismatch(loc);
    if (a.type == Type::Bool) {
        PASIC_TRY(a, to_integer(std::move(a), loc));
    }
    if (b.type == Type::Bool) {
        PASIC_TRY(b, to_integer(std::move(b), loc));
    }

    if (qb_types()) return qb_arithmetic(e.op, std::move(a), std::move(b), loc);
    return arithmetic(e.op, std::move(a), std::move(b), loc);
}

// OPTION TYPES QB: the operation, then its result checked into the
// QuickBASIC type: the wider of two INTEGER/LONG operands, SINGLE when no
// operand is a DOUBLE (or a number of unknown size).
Result<Value> Lowerer::qb_arithmetic(BinaryOp op, Value a, Value b, SourceLocation loc) {
    auto known = [](const Value& v) { return v.width != 0; };
    bool both_known = known(a) && known(b);
    std::uint8_t int_width = std::max(a.width, b.width);
    bool bits = op == BinaryOp::And || op == BinaryOp::Or || op == BinaryOp::Xor || op == BinaryOp::Eqv ||
                op == BinaryOp::Imp;
    bool integer_operands = a.type == Type::Integer && b.type == Type::Integer;
    PASIC_TRY(Value r, arithmetic(op, std::move(a), std::move(b), loc));
    if (!both_known) return r;
    if (r.type == Type::Integer) {
        if (bits || op == BinaryOp::IntDiv || op == BinaryOp::Mod) {
            // Operands were rounded into integers; no overflow here beyond
            // that of the operands, which QuickBASIC makes LONG at most.
            r.width = integer_operands ? int_width : 32;
            return r;
        }
        return narrow(std::move(r), int_width, loc);
    }
    if (r.type == Type::Double) return narrow(std::move(r), 32, loc);
    return r;
}

Result<Value> Lowerer::arithmetic(BinaryOp op, Value a, Value b, SourceLocation loc) {
    struct {
        BinaryOp op;
    } e{op};
    switch (e.op) {
        case BinaryOp::Add:
        case BinaryOp::Sub:
        case BinaryOp::Mul: {
            // Integer results raise error 6 on overflow (backends check).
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
            return emit_op(e.op == BinaryOp::IntDiv ? Op::IntDiv : Op::Mod, Type::Integer, std::move(ia), std::move(ib), loc);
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
    if (!is_numeric(v.type)) return type_mismatch(cond.loc);
    Instr in(when_true ? Op::JumpIfTrue : Op::JumpIfFalse);
    in.a = std::move(v);
    in.label = label;
    in.loc = cond.loc;
    emit(std::move(in));
    return {};
}

Result<Value> Lowerer::channel(const Expression& e) {
    PASIC_TRY(Value v, expression(e));
    if (!is_numeric(v.type)) return type_mismatch(e.loc);
    return to_integer(std::move(v), e.loc);
}

std::string_view Lowerer::source_name(const Expression& e) const {
    if (auto* n = dynamic_cast<const NameExpr*>(&e)) return n->name;
    return {};
}

// ---------------------------------------------------------- procedures

Result<Value> Lowerer::call_user(const ProcInfo& proc, const ExprList& args, SourceLocation loc, bool want_result) {
    if (args.size() != proc.params.size()) {
        return make_error(loc, std::format("{} expects {} argument{}, got {}", proc.name, proc.params.size(),
                                           proc.params.size() == 1 ? "" : "s", args.size()));
    }
    // Arguments are evaluated first; values passed "by value" go into hidden
    // variables, which are assigned only after all arguments are evaluated
    // (nested calls reuse them).
    std::vector<Arg> out(args.size());
    std::vector<std::pair<std::size_t, Value>> copies;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const ParamInfo& param = proc.params[i];
        const Expression& arg = *args[i];
        if (param.is_array) {
            auto* n = dynamic_cast<const NameExpr*>(&arg);
            if (!n || !n->has_parens || !n->args.empty()) {
                return make_error(arg.loc, std::format("argument {} of {} must be an array, written name()", i + 1, proc.name));
            }
            PASIC_TRY(LValue arr, array_variable(n->name, n->suffix, n->loc, -1));
            if (!(arr.type.type == param.type.type && arr.type.record == param.type.record)) {
                return make_error(arg.loc, std::format("parameter type mismatch for argument {} of {}", i + 1, proc.name));
            }
            out[i].ref = arr.place;
            continue;
        }
        // Variables, array elements, and record fields are passed by
        // reference if their type matches exactly.
        bool may_ref = false;
        if (auto* n = dynamic_cast<const NameExpr*>(&arg)) {
            const ProcInfo* p = find_procedure(n->name);
            bool own = mode_ == Mode::Procedure && proc_ && iequals(n->name, proc_->name);
            if (!n->has_parens) {
                // Constants, FUNCTION calls, and intrinsics (INKEY$, ERR, ...) are values.
                may_ref = !is_constant(n->name) && !p && !own && !is_intrinsic(*n);
            } else if (!n->args.empty() && !p) {
                may_ref = !is_intrinsic(*n);
            }
        } else if (dynamic_cast<const MemberExpr*>(&arg)) {
            may_ref = true;
        }
        if (may_ref) {
            PASIC_TRY(LValue lv, lvalue(arg));
            if (lv.type == param.type) {
                out[i].ref = lv.place;
                out[i].record = lv.type.type == Type::Record;
                continue;
            }
            Value v = load(lv, arg.loc);
            if (param.type.type == Type::Record) {
                return make_error(arg.loc, std::format("parameter type mismatch for argument {} of {}", i + 1, proc.name));
            }
            PASIC_TRY(v, convert(std::move(v), param.type.type, arg.loc));
            copies.emplace_back(i, std::move(v));
            continue;
        }
        if (param.type.type == Type::Record) {
            return make_error(arg.loc, std::format("argument {} of {} must be a record variable", i + 1, proc.name));
        }
        PASIC_TRY(Value v, expression(arg));
        PASIC_TRY(v, convert(std::move(v), param.type.type, arg.loc));
        copies.emplace_back(i, std::move(v));
    }
    for (auto& [i, v] : copies) {
        Value tmp = hidden_variable(proc.params[i].type.type, "arg");
        Instr in(Op::Assign, loc);
        in.result = tmp;
        in.a = std::move(v);
        emit(std::move(in));
        out[i].ref = Place{tmp, {}};
    }
    Instr call(Op::CallUser, loc);
    call.callee = proc.index;
    call.args = std::move(out);
    Value result;
    if (want_result) {
        result = new_temp(proc.result.type);
        call.result = result;
    }
    emit(std::move(call));
    return result;
}

Result<void> Lowerer::call_procedure(std::string_view name, const ExprList& args, SourceLocation loc) {
    if (const ProcInfo* p = find_procedure(name)) {
        if (p->is_function) return make_error(loc, std::format("FUNCTION {} cannot be called as a SUB", name));
        PASIC_CHECK(call_user(*p, args, loc, false));
        return {};
    }
    if (iequals(name, "ABSOLUTE")) {
        PASIC_CHECK(require_console(loc, "CALL ABSOLUTE"));
        if (args.empty()) return make_error(loc, "CALL ABSOLUTE needs the code offset as its last argument");
        for (std::size_t i = 0; i + 1 < args.size(); ++i) {
            PASIC_CHECK(expression(*args[i]));
        }
        PASIC_TRY(Value off, expression(*args.back()));
        PASIC_TRY(off, to_integer(std::move(off), args.back()->loc));
        emit_call_void(RuntimeFn::CallAbsolute, {std::move(off)}, loc);
        return {};
    }
    if (const Unsupported* u = unsupported_builtin(to_upper(name))) {
        return make_error(loc, std::format("{} is not supported in PASIC ({})", to_upper(name), u->reason));
    }
    return make_error(loc, std::format("SUB {} is not defined", name));
}

Result<void> Lowerer::exit_procedure(bool function, SourceLocation loc) {
    if (mode_ != Mode::Procedure || !proc_ || proc_->is_function != function) {
        return make_error(loc, function ? "EXIT FUNCTION or EXIT DEF not within FUNCTION or DEF FN" : "EXIT SUB not within SUB");
    }
    release_iterators(0);
    jump(end_label_);
    return {};
}

Result<void> Lowerer::gosub(const LabelRef& target, SourceLocation loc) {
    auto site = static_cast<std::int64_t>(fn_.gosub_returns.size());
    std::uint32_t ret = new_label();
    fn_.gosub_returns.push_back(ret);
    Instr in(Op::Gosub, loc);
    in.a = Value::of_int(site);
    in.label = label_ref(target.name, target.loc);
    std::uint32_t label = in.label;
    emit(std::move(in));
    note_jump(fn_.code.size() - 1, std::nullopt, label, true, loc);
    if (!active_iterators().empty()) fn_.gosub_in_iteration = true;
    place(ret);
    return {};
}

void Lowerer::gosub_return(SourceLocation loc) { emit(Instr(Op::GosubReturn, loc)); }

Result<void> Lowerer::clear(SourceLocation loc) {
    if (mode_ == Mode::Procedure) return make_error(loc, "CLEAR is only allowed in the module-level code");
    emit_call_void(RuntimeFn::Close, {Value::of_int(0)}, loc);
    if (!clear_label_) clear_label_ = new_label();
    auto site = static_cast<std::int64_t>(fn_.gosub_returns.size());
    std::uint32_t ret = new_label();
    fn_.gosub_returns.push_back(ret);
    Instr in(Op::Gosub, loc);
    in.a = Value::of_int(site);
    in.label = *clear_label_;
    emit(std::move(in));
    if (!active_iterators().empty()) fn_.gosub_in_iteration = true;
    place(ret);
    return {};
}

// The CLEAR block, after the function's code: every variable the module
// code uses, also those it uses after the CLEAR, back to its initial value.
void Lowerer::emit_clear_block() {
    if (!clear_label_) return;
    SourceLocation loc = fn_.loc;
    place(*clear_label_);
    std::size_t count = fn_.vars.size();  // default values may add temporaries
    for (std::uint32_t i = 0; i < count; ++i) {
        Variable v = fn_.vars[i];
        if (v.hidden) continue;
        Value var = Value::var(i, v.type);
        Value fresh;
        if (v.type == Type::Array) {
            auto info = find_array(v.name);
            if (!info) continue;
            auto def = default_value(info->element, loc);
            if (!def) continue;
            fresh = info->dynamic ? emit_call(RuntimeFn::Dim, Type::Array, {std::move(*def)}, loc)
                                  : emit_call(RuntimeFn::ArrayReset, Type::Array, {var, std::move(*def)}, loc);
        } else {
            TypeInfo t;
            t.type = v.type;
            if (v.type == Type::Record) {
                auto it = declared_.find(v.name);
                if (it == declared_.end()) it = module_declared_.find(v.name);
                if (it == module_declared_.end()) continue;
                t = it->second;
            } else if (auto it = fixed_length_.find(v.name); it != fixed_length_.end()) {
                t.length = it->second;
            }
            auto def = default_value(t, loc);
            if (!def) continue;
            fresh = std::move(*def);
        }
        Instr in(Op::Assign, loc);
        in.result = var;
        in.a = std::move(fresh);
        emit(std::move(in));
    }
    gosub_return(loc);
}

// Where a caught error goes in a procedure with ON LOCAL ERROR: the
// procedure's handler, the next statement (RESUME NEXT), the module's
// handler when the local one is off, or on to the caller when the error
// happened inside the handler.
void Lowerer::emit_local_trap() {
    if (!local_ || !fn_.local_trap) return;
    SourceLocation loc = fn_.end_loc.line ? fn_.end_loc : fn_.loc;
    const LocalTrap& t = *local_;
    place(*fn_.local_trap);
    std::uint32_t rethrow = new_label(), global = new_label(), next = new_label();
    Instr busy(Op::JumpIfTrue, loc);
    busy.a = Value::var(t.trapping_var, Type::Integer);
    busy.label = rethrow;
    emit(std::move(busy));
    Instr sw(Op::Switch, loc);
    sw.a = Value::var(t.entry_var, Type::Integer);
    sw.label = global;
    sw.cases.emplace_back(-1, next);
    std::vector<std::pair<std::uint32_t, const LabelRef*>> entries;
    for (const auto& [key, h] : t.handlers) {
        std::uint32_t l = new_label();
        sw.cases.emplace_back(h.first, l);
        entries.emplace_back(l, &h.second);
    }
    emit(std::move(sw));
    place(global);
    emit(Instr(Op::GlobalTrap, loc));
    place(next);
    Instr resume(Op::ResumeAt, loc);
    resume.a = Value::var(t.stmt_var, Type::Integer);
    resume.b = Value::of_int(1);
    emit(std::move(resume));
    for (const auto& [l, target] : entries) {
        place(l);
        Instr on(Op::Assign, loc);
        on.result = Value::var(t.trapping_var, Type::Integer);
        on.a = Value::of_int(-1);
        emit(std::move(on));
        goto_label(*target, target->loc);
    }
    place(rethrow);
    emit(Instr(Op::Rethrow, loc));
}

Result<void> Lowerer::on_error(const OnErrorStmt& s) {
    if (mode_ == Mode::Procedure && local_ && (s.local || s.resume_next)) {
        std::int64_t entry = s.resume_next ? -1 : 0;
        if (s.handler) {
            std::string key = to_upper(s.handler->name);
            auto it = local_->handlers.find(key);
            if (it == local_->handlers.end()) {
                auto id = static_cast<std::int64_t>(local_->handlers.size() + 1);
                it = local_->handlers.emplace(key, std::pair{id, *s.handler}).first;
            }
            entry = it->second.first;
        }
        Instr set(Op::Assign, s.loc);
        set.result = Value::var(local_->entry_var, Type::Integer);
        set.a = Value::of_int(entry);
        emit(std::move(set));
        if (entry == 0) {
            // Inside the handler, ON LOCAL ERROR GOTO 0 passes the error on.
            std::uint32_t skip = new_label();
            Instr test(Op::JumpIfFalse, s.loc);
            test.a = Value::var(local_->trapping_var, Type::Integer);
            test.label = skip;
            emit(std::move(test));
            Value err = emit_call(RuntimeFn::Err, Type::Integer, {}, s.loc);
            emit_call_void(RuntimeFn::Raise, {std::move(err)}, s.loc);
            place(skip);
        }
        return {};
    }
    std::int64_t entry = s.resume_next ? -1 : 0;
    if (s.handler) {
        if (mode_ == Mode::Procedure) {
            // The handler is module-level code; the label is checked when
            // the handler entry is built.
        }
        std::string key = to_upper(s.handler->name);
        auto it = handler_entries_.find(key);
        if (it == handler_entries_.end()) {
            it = handler_entries_.emplace(key, static_cast<std::uint32_t>(handler_entries_.size() + 1)).first;
            handler_entry_refs_.emplace_back(std::string(s.handler->name), s.handler->loc);
        }
        entry = it->second;
    }
    emit_call_void(RuntimeFn::OnErrorGoto, {Value::of_int(entry)}, s.loc);
    return {};
}

Result<void> Lowerer::resume(const ResumeStmt& s) {
    if (mode_ == Mode::Procedure && local_) {
        // In the procedure's own handler.
        std::uint32_t ok = new_label();
        Instr test(Op::JumpIfTrue, s.loc);
        test.a = Value::var(local_->trapping_var, Type::Integer);
        test.label = ok;
        emit(std::move(test));
        emit_call_void(RuntimeFn::Raise, {Value::of_int(20)}, s.loc);
        place(ok);
        Instr off(Op::Assign, s.loc);
        off.result = Value::var(local_->trapping_var, Type::Integer);
        off.a = Value::of_int(0);
        emit(std::move(off));
        emit_call_void(RuntimeFn::ErrorClear, {}, s.loc);
        if (s.kind == ResumeStmt::Kind::Label) {
            goto_label(*s.target, s.loc);
            return {};
        }
        Instr in(Op::ResumeAt, s.loc);
        in.a = Value::var(local_->stmt_var, Type::Integer);
        in.b = Value::of_int(s.kind == ResumeStmt::Kind::Next ? 1 : 0);
        emit(std::move(in));
        return {};
    }
    if (mode_ != Mode::Handler) {
        // Reached by normal control flow: no error is active.
        emit_call_void(RuntimeFn::Raise, {Value::of_int(20)}, s.loc);
        return {};
    }
    std::int64_t mode = s.kind == ResumeStmt::Kind::Retry ? 0 : 1;
    if (s.kind == ResumeStmt::Kind::Label) {
        // Execution continues at a label of the module-level code.
        auto it = main_labels_->find(to_upper(s.target->name));
        if (it == main_labels_->end()) {
            return make_error(s.target->loc, std::format("label not defined: {}", s.target->name));
        }
        auto& targets = main_fn_->resume_labels;
        auto pos = std::ranges::find(targets, it->second);
        if (pos == targets.end()) pos = targets.insert(targets.end(), it->second);
        mode = 2 + (pos - targets.begin());
    }
    Instr in(Op::Return, s.loc);
    in.a = Value::of_int(mode);
    emit(std::move(in));
    return {};
}

Result<void> Lowerer::end_program(SourceLocation loc) {
    if (mode_ == Mode::Main) {
        emit(Instr(Op::End, loc));
    } else {
        emit_call_void(RuntimeFn::EndProgram, {}, loc);
    }
    return {};
}

Result<void> Lowerer::declare_shared(const ScopeStmt& s) {
    if (mode_ != Mode::Procedure) {
        return make_error(s.loc, std::format("{} is only allowed inside SUB or FUNCTION",
                                             s.kind == ScopeStmt::Kind::Shared ? "SHARED" : "STATIC"));
    }
    bool is_static = s.kind == ScopeStmt::Kind::Static;
    for (const auto& v : s.vars) {
        PASIC_TRY(TypeInfo t, type_of(v.name, v.suffix, s.loc));
        std::string key = v.is_array ? array_key(v.name, t) : scalar_key(v.name, t);
        if (var_index_.contains(key)) {
            return make_error(s.loc, std::format("{} {} after its first use", is_static ? "STATIC" : "SHARED", v.name));
        }
        if (is_static) {
            if (local_shared_.contains(key)) return make_error(s.loc, std::format("{} is already SHARED", v.name));
            local_static_.insert(key);
            continue;
        }
        if (local_static_.contains(key)) return make_error(s.loc, std::format("{} is already STATIC", v.name));
        local_shared_.insert(key);
        if (!v.is_array) local_shared_.insert(to_upper(v.name));
    }
    return {};
}

Result<void> Lowerer::declare(const DimStmt& s) {
    for (const auto& v : s.vars) {
        TypeInfo t;
        if (v.as_type) {
            if (v.suffix != Suffix::None) return make_error(s.loc, std::format("{} has a type suffix and an AS clause", v.name));
            PASIC_TRY(t, type_ref(*v.as_type));
        } else {
            PASIC_TRY(t, type_of(v.name, v.suffix, s.loc));
        }
        std::string upper = to_upper(v.name);
        if (!v.is_array) {
            std::string key = scalar_key(v.name, t);
            if (v.as_type) {
                declared_[upper] = t;
                if (mode_ != Mode::Procedure) module_declared_[upper] = t;
            }
            if (t.type == Type::String && t.length > 0) fixed_length_[key] = t.length;
            Value var = variable_by_key(key, t.type);
            if ((t.type == Type::Record || t.length > 0) && mode_ != Mode::Handler) {
                bool saved = in_prologue_;
                in_prologue_ = true;
                to_static_prologue_ = fn_.vars[var.index].is_static;
                PASIC_TRY(Value def, default_value(t, s.loc));
                Instr in(Op::Assign, s.loc);
                in.result = var;
                in.a = std::move(def);
                emit(std::move(in));
                in_prologue_ = saved;
                to_static_prologue_ = false;
            }
            continue;
        }

        if (v.as_type) {
            declared_[upper + "()"] = t;
            if (mode_ != Mode::Procedure) module_declared_[upper + "()"] = t;
        }
        std::string key = array_key(v.name, t);
        bool is_static = !s.redim;
        for (const auto& b : v.bounds) {
            if (b.lower && !dynamic_cast<const NumberLiteral*>(b.lower.get()) && !is_constant(source_name(*b.lower))) {
                is_static = false;
            }
            if (!dynamic_cast<const NumberLiteral*>(b.upper.get()) && !is_constant(source_name(*b.upper))) {
                is_static = false;
            }
        }
        if (auto existing = arrays_.find(key); existing != arrays_.end()) {
            if (!s.redim && existing->second.dims >= 0) {
                return make_error(s.loc, std::format("array already dimensioned: {}", v.name));
            }
        }
        auto previous = arrays_.find(key);
        if (s.preserve) {
            if (previous == arrays_.end()) return make_error(s.loc, std::format("REDIM PRESERVE of undefined array {}()", v.name));
            if (previous->second.dims >= 0 && previous->second.dims != static_cast<int>(v.bounds.size())) {
                return make_error(s.loc, std::format("wrong number of dimensions for {}()", v.name));
            }
        }
        arrays_[key] = ArrayInfo{t, static_cast<int>(v.bounds.size()), !is_static};
        Value var = variable_by_key(key, Type::Array, t.type);
        if (mode_ == Mode::Handler && is_static) continue;  // allocated by module-level code

        bool saved = in_prologue_;
        in_prologue_ = is_static;
        to_static_prologue_ = is_static && fn_.vars[var.index].is_static;
        PASIC_TRY(Value def, default_value(t, s.loc));
        std::vector<Value> args{std::move(def)};
        for (const auto& b : v.bounds) {
            Value lo = Value::of_int(option_base_);
            if (b.lower) {
                PASIC_TRY(lo, expression(*b.lower));
                PASIC_TRY(lo, to_integer(std::move(lo), b.lower->loc));
            }
            PASIC_TRY(Value hi, expression(*b.upper));
            PASIC_TRY(hi, to_integer(std::move(hi), b.upper->loc));
            if (lo.kind == Value::Kind::Int && hi.kind == Value::Kind::Int && hi.int_value < lo.int_value) {
                in_prologue_ = saved;
                to_static_prologue_ = false;
                return make_error(s.loc, "subscript out of range");
            }
            args.push_back(std::move(lo));
            args.push_back(std::move(hi));
        }
        Value arr = emit_call(RuntimeFn::Dim, Type::Array, std::move(args), s.loc);
        // REDIM PRESERVE: elements whose subscripts exist in both arrays are kept.
        if (s.preserve) arr = emit_call(RuntimeFn::ArrayPreserve, Type::Array, {var, std::move(arr)}, s.loc);
        Instr in(Op::Assign, s.loc);
        in.result = var;
        in.a = std::move(arr);
        emit(std::move(in));
        in_prologue_ = saved;
        to_static_prologue_ = false;
    }
    return {};
}

// ------------------------------------------------------- binary layout

std::optional<std::int64_t> Lowerer::byte_size(const TypeInfo& t) const {
    switch (t.type) {
        case Type::Integer: return t.bytes == 4 ? 4 : 2;
        case Type::Double: return t.bytes == 4 ? 4 : 8;
        case Type::String:
            if (t.length > 0) return t.length;
            return std::nullopt;
        case Type::Record: {
            std::int64_t total = 0;
            for (const auto& f : records_[static_cast<std::size_t>(t.record)].fields) total += byte_size(f.type).value_or(0);
            return total;
        }
        default: return std::nullopt;
    }
}

std::optional<TypeInfo> Lowerer::variable_type(const Expression& e) const {
    if (auto* m = dynamic_cast<const MemberExpr*>(&e)) {
        auto t = variable_type(*m->base);
        std::string_view rest = m->field;
        while (t) {
            if (t->type != Type::Record) return std::nullopt;
            std::size_t dot = rest.find('.');
            std::string field = to_upper(rest.substr(0, dot));
            const RecordType& rec = records_[static_cast<std::size_t>(t->record)];
            auto f = std::ranges::find_if(rec.fields, [&](const RecordField& rf) { return rf.name == field; });
            if (f == rec.fields.end()) return std::nullopt;
            t = f->type;
            if (dot == std::string_view::npos) return t;
            rest = rest.substr(dot + 1);
        }
        return std::nullopt;
    }
    auto* n = dynamic_cast<const NameExpr*>(&e);
    if (!n || find_procedure(n->name) || is_constant(n->name)) return std::nullopt;
    if (n->has_parens && is_intrinsic(*n)) return std::nullopt;
    // `rec.field.inner` lexes as one dotted name (scalar_variable).
    if (std::size_t dot = n->name.find('.'); !n->has_parens && dot != std::string::npos && dot > 0) {
        auto t = type_of(std::string_view(n->name).substr(0, dot), Suffix::None, n->loc);
        if (t && t->type == Type::Record) {
            std::optional<TypeInfo> cur = *t;
            std::string_view rest = std::string_view(n->name).substr(dot + 1);
            while (cur && !rest.empty()) {
                if (cur->type != Type::Record) return std::nullopt;
                std::size_t next = rest.find('.');
                std::string field = to_upper(rest.substr(0, next));
                const RecordType& rec = records_[static_cast<std::size_t>(cur->record)];
                auto f = std::ranges::find_if(rec.fields, [&](const RecordField& rf) { return rf.name == field; });
                if (f == rec.fields.end()) return std::nullopt;
                cur = f->type;
                rest = next == std::string_view::npos ? std::string_view{} : rest.substr(next + 1);
            }
            return cur;
        }
    }
    std::string upper = to_upper(n->name);
    if (n->has_parens) {
        // Array element: an unsuffixed array may be declared AS type.
        if (n->suffix == Suffix::None) {
            if (auto it = declared_.find(upper + "()"); it != declared_.end()) return it->second;
            if (auto it = module_declared_.find(upper + "()"); it != module_declared_.end()) return it->second;
        }
    }
    auto t = type_of(n->name, n->suffix, n->loc);
    if (!t) return std::nullopt;
    return *t;
}

LValue Lowerer::stable(LValue lv) {
    for (auto& v : lv.place.path) v = keep(std::move(v), "sub");
    return lv;
}

Result<Value> Lowerer::storage_size(const LValue& lv, SourceLocation loc) {
    if (auto n = byte_size(lv.type)) return Value::of_int(*n);
    return emit_call(RuntimeFn::Len, Type::Integer, {load(lv, loc)}, loc);
}

Result<Value> Lowerer::encode_bytes(const LValue& lv, SourceLocation loc) {
    switch (lv.type.type) {
        case Type::Integer:
            return emit_call(lv.type.bytes == 4 ? RuntimeFn::Mkl : RuntimeFn::Mki, Type::String, {load(lv, loc)}, loc);
        case Type::Double:
            return emit_call(lv.type.bytes == 4 ? RuntimeFn::Mks : RuntimeFn::Mkd, Type::String, {load(lv, loc)}, loc);
        case Type::String: return load(lv, loc);
        case Type::Record: {
            Value out;
            for (const auto& f : records_[static_cast<std::size_t>(lv.type.record)].fields) {
                LValue field = lv;
                field.place.path.push_back(Value::of_string(f.php));
                field.type = f.type;
                PASIC_TRY(Value part, encode_bytes(field, loc));
                out = out.is_none() ? std::move(part) : emit_op(Op::Concat, Type::String, std::move(out), std::move(part), loc);
            }
            if (out.is_none()) return Value::of_string("");
            return out;
        }
        default: return make_error(loc, "type mismatch");
    }
}

Result<void> Lowerer::decode_bytes(const LValue& lv, Value data, std::int64_t offset, SourceLocation loc) {
    if (lv.type.type == Type::Record) {
        for (const auto& f : records_[static_cast<std::size_t>(lv.type.record)].fields) {
            LValue field = lv;
            field.place.path.push_back(Value::of_string(f.php));
            field.type = f.type;
            PASIC_CHECK(decode_bytes(field, data, offset, loc));
            offset += byte_size(f.type).value_or(0);
        }
        return {};
    }
    auto size = byte_size(lv.type);
    Value piece = size ? emit_call(RuntimeFn::Mid, Type::String, {data, Value::of_int(offset + 1), Value::of_int(*size)}, loc)
                       : data;  // variable-length string: all of it
    Value v;
    switch (lv.type.type) {
        case Type::Integer:
            v = emit_call(lv.type.bytes == 4 ? RuntimeFn::Cvl : RuntimeFn::Cvi, Type::Integer, {std::move(piece)}, loc);
            break;
        case Type::Double:
            v = emit_call(lv.type.bytes == 4 ? RuntimeFn::Cvs : RuntimeFn::Cvd, Type::Double, {std::move(piece)}, loc);
            break;
        case Type::String: v = std::move(piece); break;
        default: return make_error(loc, "type mismatch");
    }
    return store(lv, std::move(v), loc);
}

Result<LValue> Lowerer::whole_array(const Expression& e) {
    auto* n = dynamic_cast<const NameExpr*>(&e);
    if (!n || !n->args.empty()) return make_error(e.loc, "expected an array name");
    return array_variable(n->name, n->suffix, n->loc, -1);
}

Result<void> Lowerer::erase(const Expression& e) {
    PASIC_TRY(LValue arr, whole_array(e));
    auto* n = static_cast<const NameExpr*>(&e);
    auto info = find_array(array_key(n->name, arr.type));
    PASIC_TRY(Value def, default_value(arr.type, e.loc));
    // A static array keeps its bounds and is reset; a dynamic array is freed
    // until the next REDIM (an array without dimensions: any subscript
    // raises error 9).
    Value fresh = info && info->dynamic ? emit_call(RuntimeFn::Dim, Type::Array, {std::move(def)}, e.loc)
                                        : emit_call(RuntimeFn::ArrayReset, Type::Array, {arr.place.base, std::move(def)}, e.loc);
    Instr in(Op::Assign, e.loc);
    in.result = arr.place.base;
    in.a = std::move(fresh);
    emit(std::move(in));
    return {};
}

// ---------------------------------------------------------- statements

Result<void> Lowerer::statements(const StmtList& body) {
    for (const auto& s : body) {
        SourceLocation saved = current_loc_;
        auto saved_stmt = current_stmt_;
        current_loc_ = s->loc;
        const Statement& stmt = *s;

        std::optional<ResumePoint> point;
        if (fn_.traps_errors && !is_declarative(stmt)) {
            point = ResumePoint{new_label(), new_label()};
            auto id = static_cast<std::uint32_t>(fn_.resume_points.size());
            fn_.resume_points.push_back(*point);
            place(point->start);
            current_stmt_ = id;
            remark();
        }

        if (uses_tron_ && !is_declarative(stmt)) {
            emit_call_void(RuntimeFn::TraceLine, {Value::of_int(s->loc.line)}, s->loc);
        }
        auto it = lowerings_.find(std::type_index(typeid(stmt)));
        Result<void> r = it != lowerings_.end()
                             ? it->second(*this, *s)
                             : make_error(s->loc, std::format("{} is not supported by the compiler yet", statement_name(*s)));
        if (point) place(point->next);
        current_loc_ = saved;
        current_stmt_ = saved_stmt;
        if (!r) report(std::move(r.error()));
    }
    return {};
}

void Lowerer::begin_function(Function::Kind kind, std::string name, Mode mode) {
    fn_ = {};
    fn_.kind = kind;
    fn_.name = std::move(name);
    mode_ = mode;
    prologue_.clear();
    in_prologue_ = false;
    static_prologue_.clear();
    to_static_prologue_ = false;
    static_procedure_ = false;
    local_static_.clear();
    var_index_.clear();
    arrays_.clear();
    declared_.clear();
    fixed_length_.clear();
    local_shared_.clear();
    constants_.clear();
    php_constants_.clear();
    labels_.clear();
    loops_.clear();
    pending_jumps_.clear();
    label_iterators_.clear();
    current_stmt_.reset();
    clear_label_.reset();
    end_label_ = new_label();
}

Function Lowerer::finish_function() {
    (void)resolve_jumps();
    for (const auto& [name, info] : labels_) {
        if (!info.defined) report(Diagnostic{info.first_ref, std::format("label not defined: {}", info.spelling)});
    }
    if (!static_prologue_.empty()) {
        // Static arrays and records are set up on the first call only:
        //   if .static_init goto skip; <setup>; .static_init = -1; skip:
        auto guard = static_cast<std::uint32_t>(fn_.vars.size());
        fn_.vars.push_back(Variable{".static_init", Type::Integer, true, false, Type::Integer, true});
        std::uint32_t skip = new_label();
        std::vector<Instr> code;
        Instr test(Op::JumpIfTrue, fn_.loc);
        test.a = Value::var(guard, Type::Integer);
        test.label = skip;
        code.push_back(std::move(test));
        for (auto& in : static_prologue_) code.push_back(std::move(in));
        Instr set(Op::Assign, fn_.loc);
        set.result = Value::var(guard, Type::Integer);
        set.a = Value::of_int(-1);
        code.push_back(std::move(set));
        Instr label(Op::Label, fn_.loc);
        label.label = skip;
        code.push_back(std::move(label));
        prologue_.insert(prologue_.begin(), std::make_move_iterator(code.begin()), std::make_move_iterator(code.end()));
        static_prologue_.clear();
    }
    Function fn = std::move(fn_);
    fn.code.insert(fn.code.begin(), std::make_move_iterator(prologue_.begin()), std::make_move_iterator(prologue_.end()));
    prologue_.clear();
    return fn;
}

Result<void> Lowerer::lower_procedure(const ProcInfo& proc) {
    const ProcedureStmt& def = *proc.def;
    std::string display = to_upper(def.name) + std::string(lexer::suffix_text(def.suffix));
    begin_function(proc.is_function ? Function::Kind::Function : Function::Kind::Sub, display, Mode::Procedure);
    proc_ = &proc;
    fn_.loc = def.loc;
    fn_.end_loc = def.end_loc;
    fn_.traps_errors = uses_on_error_;
    current_loc_ = def.loc;

    // Parameters come first.
    for (std::size_t i = 0; i < def.params.size(); ++i) {
        const Param& p = def.params[i];
        const ParamInfo& info = proc.params[i];
        std::string upper = to_upper(p.name);
        if (p.as_type) declared_[p.is_array ? upper + "()" : upper] = info.type;
        std::string key = p.is_array ? array_key(p.name, info.type) : scalar_key(p.name, info.type);
        if (var_index_.contains(key)) return make_error(def.loc, std::format("duplicate parameter {}", p.name));
        auto index = static_cast<std::uint32_t>(fn_.vars.size());
        fn_.vars.push_back(Variable{key, p.is_array ? Type::Array : info.type.type, false, false, info.type.type});
        var_index_.emplace(key, index);
        fn_.params.push_back(true);
        if (p.is_array) arrays_[key] = ArrayInfo{info.type, -1};
        if (!p.is_array && info.type.type == Type::Record) {
            // PHP callers may pass anything (designs/RECORDCLASSES.md).
            in_prologue_ = true;
            emit_call_void(RuntimeFn::RecordCheck,
                           {Value::var(index, Type::Record),
                            Value::of_string(records_[static_cast<std::size_t>(info.type.record)].php)},
                           def.loc);
            in_prologue_ = false;
        }
    }
    if (proc.is_function) {
        std::string key = scalar_key(def.name, proc.result);
        auto index = static_cast<std::uint32_t>(fn_.vars.size());
        fn_.vars.push_back(Variable{key, proc.result.type, false, false, Type::Integer});
        var_index_.emplace(key, index);
        fn_.result_var = index;
        fn_.result_type = proc.result.type;
    }
    // After the parameters, which come first.
    local_.reset();
    if (local_error_procs_.contains(to_upper(def.name))) {
        fn_.traps_errors = true;
        fn_.local_trap = new_label();
        LocalTrap trap{};
        trap.entry_var = hidden_variable(Type::Integer, "local_entry").index;
        trap.trapping_var = hidden_variable(Type::Integer, "trapping").index;
        trap.stmt_var = hidden_variable(Type::Integer, "resume_stmt").index;
        fn_.trap_stmt_var = trap.stmt_var;
        in_prologue_ = true;
        for (std::uint32_t v : {trap.entry_var, trap.trapping_var, trap.stmt_var}) {
            Instr in(Op::Assign, def.loc);
            in.result = Value::var(v, Type::Integer);
            in.a = Value::of_int(0);
            emit(std::move(in));
        }
        in_prologue_ = false;
        local_ = std::move(trap);
    }
    // SUB/FUNCTION ... STATIC: every local variable is static.
    static_procedure_ = def.is_static;
    def_fn_ = def.def_fn;

    (void)statements(def.body);
    place(end_label_);
    Instr ret(Op::Return);
    ret.loc = def.loc;
    if (fn_.result_var) ret.a = Value::var(*fn_.result_var, proc.result.type);
    emit(std::move(ret));
    emit_local_trap();
    local_.reset();
    def_fn_ = false;
    proc_ = nullptr;
    return {};
}

std::expected<Module, std::vector<Diagnostic>> Lowerer::lower(const Program& program) {
    diagnostics_.clear();
    (void)collect(program.body, true);

    // Procedure signatures.
    std::uint32_t next_index = 0;
    for (const auto& s : program.body) {
        auto* p = dynamic_cast<const ProcedureStmt*>(s.get());
        if (!p) continue;
        std::string key = to_upper(p->name);
        if (procedures_.contains(key)) {
            report(Diagnostic{p->loc, std::format("duplicate definition of {}", p->name)});
            continue;
        }
        ProcInfo info{next_index, p->is_function, std::string(p->name), {}, {}, p};
        bool ok = true;
        if (p->is_function) {
            auto t = type_of(p->name, p->suffix, p->loc);
            if (!t) {
                report(t.error());
                ok = false;
            } else {
                info.result = *t;
            }
        }
        for (const auto& param : p->params) {
            Result<TypeInfo> t = param.as_type ? type_ref(*param.as_type) : type_of(param.name, param.suffix, p->loc);
            if (!t) {
                report(t.error());
                ok = false;
                continue;
            }
            if (t->type == Type::String && t->length > 0) {
                report(Diagnostic{p->loc, "fixed-length string parameters are not supported"});
                ok = false;
            }
            info.params.push_back(ParamInfo{*t, param.is_array});
        }
        if (!ok) continue;
        auto [it, _] = procedures_.emplace(key, std::move(info));
        procedure_order_.push_back(&it->second);
        ++next_index;
    }
    // DECLAREs must match the definitions; DIM SHARED declarations are
    // visible to all procedures.
    std::function<void(const StmtList&)> scan = [&](const StmtList& list) {
        for (const auto& s : list) {
            if (auto* d = dynamic_cast<const DeclareStmt*>(s.get())) {
                const ProcInfo* p = find_procedure(d->name);
                if (p && (p->is_function != d->is_function || p->params.size() != d->params.size())) {
                    report(Diagnostic{d->loc, std::format("DECLARE does not match the definition of {}", d->name)});
                }
            } else if (auto* dim = dynamic_cast<const DimStmt*>(s.get()); dim && dim->shared) {
                for (const auto& v : dim->vars) {
                    Result<TypeInfo> t = v.as_type ? type_ref(*v.as_type) : type_of(v.name, v.suffix, dim->loc);
                    if (!t) continue;
                    if (v.as_type) module_declared_[to_upper(v.name) + (v.is_array ? "()" : "")] = *t;
                    if (v.is_array) {
                        shared_arrays_[array_key(v.name, *t)] = ArrayInfo{*t, static_cast<int>(v.bounds.size())};
                    } else {
                        shared_scalars_[scalar_key(v.name, *t)] = *t;
                        shared_scalars_[to_upper(v.name)] = *t;
                    }
                }
            }
            for_each_body(*s, scan);
        }
    };
    scan(program.body);

    Module module;
    module.data = data_;

    // Module-level code.
    begin_function(Function::Kind::Main, "", Mode::Main);
    fn_.traps_errors = uses_on_error_;
    fn_.loc = {1, 1};
    // The classes of the TYPEs, before any record exists.
    in_prologue_ = true;
    for (const auto& rec : records_) {
        emit_call_void(RuntimeFn::RecordClass,
                       {Value::of_string(rec.php), Value::of_string(rec.layout), Value::of_int(rec.loc.line),
                        Value::of_int(rec.loc.file)},
                       rec.loc);
    }
    in_prologue_ = false;
    (void)statements(program.body);
    end_program(program.body.empty() ? SourceLocation{1, 1} : program.body.back()->loc);
    emit_clear_block();
    std::map<std::string, std::uint32_t, std::less<>> main_labels;
    for (const auto& [key, info] : labels_) main_labels.emplace(key, info.id);
    module.main = finish_function();
    module_arrays_ = arrays_;
    main_labels_ = &main_labels;
    main_fn_ = &module.main;

    for (const ProcInfo* p : procedure_order_) {
        (void)lower_procedure(*p);
        module.procedures.push_back(finish_function());
    }

    if (uses_on_error_) {
        // The handler entry: module-level code entered at a handler label.
        begin_function(Function::Kind::Handler, ".handler", Mode::Handler);
        fn_.loc = {1, 1};
        auto index = static_cast<std::uint32_t>(fn_.vars.size());
        fn_.vars.push_back(Variable{".entry", Type::Integer, true, false, Type::Integer});
        fn_.params.push_back(false);
        Instr sw(Op::Switch, {1, 1});
        sw.a = Value::var(index, Type::Integer);
        std::uint32_t bad = new_label();
        sw.label = bad;
        // Handler entries can be added while lowering procedures; take them all.
        for (const auto& [name, loc] : handler_entry_refs_) {
            if (!main_labels.contains(to_upper(name))) {
                report(Diagnostic{loc, std::format("label not defined: {}", name)});
                continue;
            }
            sw.cases.emplace_back(handler_entries_[to_upper(name)], label_ref(name, loc));
        }
        emit(std::move(sw));
        (void)statements(program.body);
        // Falling off the end of the module code inside the handler.
        emit_call_void(RuntimeFn::Raise, {Value::of_int(19)}, {1, 1});
        place(bad);
        emit_call_void(RuntimeFn::Raise, {Value::of_int(51)}, {1, 1});
        Instr ret(Op::Return);
        ret.a = Value::of_int(0);
        emit(std::move(ret));
        emit_clear_block();
        module.handler = finish_function();
    }

    if (!diagnostics_.empty()) {
        std::ranges::stable_sort(diagnostics_, less_loc);
        return std::unexpected(std::move(diagnostics_));
    }
    return module;
}

}  // namespace pasic::ir
