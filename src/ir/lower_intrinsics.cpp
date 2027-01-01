// Intrinsic functions (DESIGN.md section 17): CHR$, LEN, MID$, ...
//
// Most map to a runtime-library call; a few fold or lower to native
// operations. Console intrinsics (INKEY$, CSRLIN, POS, PEEK, VARPTR, VARSEG)
// need the console capability.

module;

#include "common/macros.hpp"


module pasic.ir;

import std;

import :lower;

namespace pasic::ir {

using namespace pasic::ast;
using lexer::Suffix;

namespace {

// Name with suffix, upper case: "MID$", "LEN".
std::string intrinsic_key(const NameExpr& n) { return to_upper(n.name) + std::string(lexer::suffix_text(n.suffix)); }

// GLOBAL$, GET%, ... (DESIGN.md section 11): source number by name.
const std::map<std::string, std::int64_t, std::less<>>& superglobal_sources() {
    static const std::map<std::string, std::int64_t, std::less<>> sources{
        {"GLOBAL", 0}, {"GET", 1}, {"POST", 2}, {"COOKIE", 3}, {"SERVER", 4}, {"ENVIRON", 5}};
    return sources;
}

const std::set<std::string, std::less<>>& intrinsic_names() {
    static const std::set<std::string, std::less<>> names = [] {
        std::set<std::string, std::less<>> out{
        "LEN",    "CHR$",  "ASC",   "SPACE$", "STRING$", "STR$",   "VAL",    "LEFT$",   "RIGHT$",  "MID$",
        "LTRIM$", "RTRIM$", "UCASE$", "LCASE$", "INSTR",  "HEX$",   "OCT$",   "MKD$",    "CVD",     "MKS$",
        "CVS",    "MKI$",  "CVI",   "MKL$",   "CVL",     "DATE$",  "TIME$",  "TIMER",   "INT",     "FIX",
        "ABS",    "SGN",   "SQR",   "SIN",    "COS",     "TAN",    "ATN",    "EXP",     "LOG",     "RND",
        "CINT",   "CLNG",  "CDBL",  "CSNG",   "ERR",     "ERL",    "ERR$",   "EOF",     "LOF",     "FREEFILE",
        "LBOUND", "UBOUND", "INKEY$", "CSRLIN", "POS", "PLAY", "INPUT$", "SEEK", "LOC",    "PEEK",   "VARPTR", "VARSEG",
        "COMMAND$", "NEW", "NEW@", "METHOD", "POINT", "PMAP", "IMAGE@",
        "VARPTR$", "SCREEN", "LPOS", "MKSMBF$", "CVSMBF", "MKDMBF$", "CVDMBF", "FILEATTR", "FRE",
        };
        for (const char* suffix : {"$", "%", "&", "!", "#", "@"}) out.insert(std::string("METHOD") + suffix);
        for (const auto& [name, source] : superglobal_sources()) {
            for (const char* suffix : {"$", "%", "&", "!", "#", "@"}) {
                if (source == 5 && std::string_view(suffix) == "@") continue;  // ENVIRON values are strings
                out.insert(name + suffix);
            }
        }
        return out;
    }();
    return names;
}

std::unexpected<Diagnostic> arity(const NameExpr& n, std::string_view expected) {
    return make_error(n.loc, std::format("{} expects {}", intrinsic_key(n), expected));
}

}  // namespace

namespace {
// METHOD and NEW are functions only with parentheses: older programs use
// names such as new$ for variables.
bool object_call(const NameExpr& n) { return iequals(n.name, "METHOD") || iequals(n.name, "NEW"); }
}  // namespace

bool Lowerer::is_intrinsic(const NameExpr& n) const {
    if (is_php_array_function(n)) return true;
    if (object_call(n) && !n.has_parens) return false;
    return intrinsic_names().contains(intrinsic_key(n));
}

Result<Value> Lowerer::varptr(const NameExpr& n, bool segment) {
    PASIC_CHECK(require_console(n.loc, segment ? "VARSEG" : "VARPTR"));
    if (n.args.size() != 1) return arity(n, "one variable");
    PASIC_TRY(LValue lv, lvalue(*n.args[0]));
    const std::string& name = fn_.vars[lv.place.base.index].name;
    Value key = Value::of_int(0);
    std::int64_t size = 0;
    if (lv.place.path.size() == 1 && fn_.vars[lv.place.base.index].type == Type::Array) {
        key = std::move(lv.place.path[0]);
        switch (lv.type.type) {
            case Type::Integer: size = 2; break;
            case Type::Double: size = 8; break;
            case Type::String: size = 4; break;
            default: return make_error(n.loc, "VARPTR of record elements is not supported");
        }
    } else if (!lv.place.path.empty()) {
        return make_error(n.loc, "VARPTR of record fields is not supported");
    }
    if (segment) return emit_call(RuntimeFn::VarSeg, Type::Integer, {Value::of_string(name), std::move(key)}, n.loc);
    return emit_call(RuntimeFn::VarPtr, Type::Integer, {Value::of_string(name), std::move(key), Value::of_int(size)}, n.loc);
}

std::optional<Result<Value>> Lowerer::intrinsic(const NameExpr& n) {
    std::string key = intrinsic_key(n);
    if (!is_intrinsic(n)) return std::nullopt;
    const SourceLocation loc = n.loc;
    const std::size_t argc = n.args.size();
    if (object_call(n)) return php_object_call(iequals(n.name, "NEW"), n.args, n.suffix, true, loc);
    if (auto r = php_array_function(n)) return std::move(*r);

    auto arg = [&](std::size_t i) { return expression(*n.args[i]); };
    auto str = [&](std::size_t i) -> Result<Value> {
        PASIC_TRY(Value v, expression(*n.args[i]));
        if (v.type != Type::String) return make_error(n.args[i]->loc, "type mismatch");
        return v;
    };
    auto dbl = [&](std::size_t i) { return expression_as(*n.args[i], Type::Double); };
    auto num = [&](std::size_t i) -> Result<Value> {
        PASIC_TRY(Value v, expression(*n.args[i]));
        if (v.type == Type::String || v.type == Type::Opaque) return make_error(n.args[i]->loc, "type mismatch");
        if (v.type == Type::Bool) return to_integer(std::move(v), n.args[i]->loc);
        return v;
    };
    auto integer = [&](std::size_t i) -> Result<Value> {
        PASIC_TRY(Value v, num(i));
        return to_integer(std::move(v), n.args[i]->loc);
    };
    auto call1 = [&](RuntimeFn fn, Type ret, Result<Value> a) -> Result<Value> {
        if (!a) return std::unexpected(std::move(a.error()));
        return emit_call(fn, ret, {std::move(*a)}, loc);
    };
    auto one = [&](std::string_view what) -> Result<void> {
        if (argc != 1 || !n.has_parens) return arity(n, what);
        return {};
    };
    auto none = [&]() -> Result<void> {
        if (n.has_parens) return make_error(loc, std::format("{} takes no arguments", key));
        return {};
    };

    // ---- PHP environment (DESIGN.md section 11)
    if (key == "COMMAND$") {
        PASIC_CHECK(none());
        return emit_call(RuntimeFn::Command, Type::String, {}, loc);
    }
    if (auto source = superglobal_sources().find(to_upper(n.name)); source != superglobal_sources().end()) {
        if (argc < 1 || argc > 2) return arity(n, "a name and an optional default");
        PASIC_TRY(Type type, type_of_suffix(n.suffix, loc));
        PASIC_TRY(Value name, arg(0));
        if (source->second == 5 && argc == 1 && name.type != Type::String) {
            // ENVIRON$(n): the nth environment entry, "NAME=value".
            if (type != Type::String) return make_error(loc, "ENVIRON$(n) returns a string");
            PASIC_TRY(name, to_integer(std::move(name), n.args[0]->loc));
            return emit_call(RuntimeFn::EnvironIndex, Type::String, {std::move(name)}, loc);
        }
        if (name.type != Type::String) return make_error(n.args[0]->loc, "type mismatch");
        Value fallback = Value::null();
        if (argc == 2) {
            PASIC_TRY(fallback, expression_as(*n.args[1], type));
            if (type == Type::Opaque && fallback.type != Type::Opaque) return make_error(n.args[1]->loc, "type mismatch");
            fallback.type = Type::Opaque;  // passed as is
        }
        return emit_call(RuntimeFn::Superglobal, type,
                         {Value::of_int(source->second), std::move(name), Value::of_int(php_kind(type)), std::move(fallback)}, loc);
    }

    // ---- strings
    if (key == "LEN") {
        PASIC_CHECK(one("one string"));
        // LEN of a numeric or record variable: its size in a file.
        if (auto t = variable_type(*n.args[0]); t && t->type != Type::String) {
            if (auto size = byte_size(*t)) return Value::of_int(*size);
        }
        return call1(RuntimeFn::Len, Type::Integer, str(0));
    }
    if (key == "CHR$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Chr, Type::String, integer(0)); }
    if (key == "ASC") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Asc, Type::Integer, str(0)); }
    if (key == "SPACE$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Space, Type::String, integer(0)); }
    if (key == "STRING$") {
        if (argc != 2) return arity(n, "a count and a character code or string");
        PASIC_TRY(Value count, integer(0));
        PASIC_TRY(Value what, arg(1));
        if (what.type == Type::String) return emit_call(RuntimeFn::StringStr, Type::String, {count, what}, loc);
        PASIC_TRY(what, to_integer(std::move(what), n.args[1]->loc));
        return emit_call(RuntimeFn::StringChr, Type::String, {count, what}, loc);
    }
    if (key == "STR$") {
        PASIC_CHECK(one("one number"));
        PASIC_TRY(Value v, num(0));
        RuntimeFn fn = v.type == Type::Integer ? RuntimeFn::StrInteger
                       : v.width == 32          ? RuntimeFn::StrSingle
                                                : RuntimeFn::StrDouble;
        return emit_call(fn, Type::String, {v}, loc);
    }
    if (key == "VAL") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Val, Type::Double, str(0)); }
    if (key == "LEFT$" || key == "RIGHT$") {
        if (argc != 2) return arity(n, "a string and a length");
        PASIC_TRY(Value s, str(0));
        PASIC_TRY(Value len, integer(1));
        return emit_call(key == "LEFT$" ? RuntimeFn::Left : RuntimeFn::Right, Type::String, {s, len}, loc);
    }
    if (key == "MID$") {
        if (argc != 2 && argc != 3) return arity(n, "a string, a start, and an optional length");
        PASIC_TRY(Value s, str(0));
        PASIC_TRY(Value start, integer(1));
        Value len = Value::of_int(-1);
        if (argc == 3) {
            PASIC_TRY(len, integer(2));
        }
        return emit_call(RuntimeFn::Mid, Type::String, {s, start, len}, loc);
    }
    if (key == "LTRIM$") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::LTrim, Type::String, str(0)); }
    if (key == "RTRIM$") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::RTrim, Type::String, str(0)); }
    if (key == "UCASE$") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::UCase, Type::String, str(0)); }
    if (key == "LCASE$") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::LCase, Type::String, str(0)); }
    if (key == "INSTR") {
        if (argc != 2 && argc != 3) return arity(n, "an optional start and two strings");
        Value start = Value::of_int(1);
        std::size_t first = 0;
        if (argc == 3) {
            PASIC_TRY(start, integer(0));
            first = 1;
        }
        PASIC_TRY(Value s, str(first));
        PASIC_TRY(Value find, str(first + 1));
        return emit_call(RuntimeFn::InStr, Type::Integer, {start, s, find}, loc);
    }
    if (key == "HEX$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Hex, Type::String, integer(0)); }
    if (key == "OCT$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Oct, Type::String, integer(0)); }
    if (key == "MKD$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Mkd, Type::String, dbl(0)); }
    if (key == "MKS$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Mks, Type::String, dbl(0)); }
    if (key == "MKI$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Mki, Type::String, integer(0)); }
    if (key == "MKL$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Mkl, Type::String, integer(0)); }
    if (key == "CVD") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Cvd, Type::Double, str(0)); }
    if (key == "CVS") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Cvs, Type::Double, str(0)); }
    if (key == "MKSMBF$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Mksmbf, Type::String, dbl(0)); }
    if (key == "CVSMBF") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Cvsmbf, Type::Double, str(0)); }
    if (key == "MKDMBF$") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Mkdmbf, Type::String, dbl(0)); }
    if (key == "CVDMBF") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Cvdmbf, Type::Double, str(0)); }
    if (key == "CVI") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Cvi, Type::Integer, str(0)); }
    if (key == "CVL") { PASIC_CHECK(one("one string")); return call1(RuntimeFn::Cvl, Type::Integer, str(0)); }
    if (key == "DATE$") { PASIC_CHECK(none()); return emit_call(RuntimeFn::Date, Type::String, {}, loc); }
    if (key == "TIME$") { PASIC_CHECK(none()); return emit_call(RuntimeFn::Time, Type::String, {}, loc); }

    // ---- numbers
    if (key == "TIMER") { PASIC_CHECK(none()); return emit_call(RuntimeFn::Timer, Type::Double, {}, loc); }
    if (key == "INT" || key == "FIX") {
        PASIC_CHECK(one("one number"));
        PASIC_TRY(Value v, num(0));
        if (v.type == Type::Integer) return v;
        return emit_call(key == "INT" ? RuntimeFn::Int : RuntimeFn::Fix, Type::Double, {v}, loc);
    }
    if (key == "ABS") {
        PASIC_CHECK(one("one number"));
        PASIC_TRY(Value v, num(0));
        Type t = v.type;
        return emit_call(RuntimeFn::Abs, t, {v}, loc);
    }
    if (key == "SGN") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Sgn, Type::Integer, dbl(0)); }
    if (key == "SQR") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Sqr, Type::Double, dbl(0)); }
    if (key == "SIN") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Sin, Type::Double, dbl(0)); }
    if (key == "COS") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Cos, Type::Double, dbl(0)); }
    if (key == "TAN") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Tan, Type::Double, dbl(0)); }
    if (key == "ATN") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Atn, Type::Double, dbl(0)); }
    if (key == "EXP") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Exp, Type::Double, dbl(0)); }
    if (key == "LOG") { PASIC_CHECK(one("one number")); return call1(RuntimeFn::Log, Type::Double, dbl(0)); }
    if (key == "RND") {
        if (argc > 1) return arity(n, "an optional number");
        Value seed = Value::of_double(1.0);
        if (argc == 1) {
            PASIC_TRY(seed, dbl(0));
        }
        Value r = emit_call(RuntimeFn::Rnd, Type::Double, {seed}, loc);
        if (qb_types()) r.width = 32;  // RND is a SINGLE
        return r;
    }
    if (key == "CINT" || key == "CLNG") {
        PASIC_CHECK(one("one number"));
        PASIC_TRY(Value v, integer(0));
        if (!qb_types()) return v;
        return narrow(std::move(v), key == "CINT" ? 16 : 32, loc);
    }
    if (key == "CDBL" || key == "CSNG") {
        PASIC_CHECK(one("one number"));
        PASIC_TRY(Value v, dbl(0));
        if (!qb_types()) return v;
        return narrow(std::move(v), key == "CSNG" ? 32 : 0, loc);
    }

    // ---- errors and files
    if (key == "ERR") { PASIC_CHECK(none()); return emit_call(RuntimeFn::Err, Type::Integer, {}, loc); }
    if (key == "ERL") { PASIC_CHECK(none()); return emit_call(RuntimeFn::Erl, Type::Integer, {}, loc); }
    if (key == "ERR$") { PASIC_CHECK(none()); return emit_call(RuntimeFn::ErrDescription, Type::String, {}, loc); }
    if (key == "EOF") { PASIC_CHECK(one("a file number")); return call1(RuntimeFn::Eof, Type::Integer, integer(0)); }
    if (key == "LOF") { PASIC_CHECK(one("a file number")); return call1(RuntimeFn::Lof, Type::Integer, integer(0)); }
    if (key == "FREEFILE") { PASIC_CHECK(none()); return emit_call(RuntimeFn::FreeFile, Type::Integer, {}, loc); }
    if (key == "FILEATTR") {
        if (argc != 2) return arity(n, "a file number and an attribute (1 or 2)");
        PASIC_TRY(Value number, integer(0));
        PASIC_TRY(Value attribute, integer(1));
        return emit_call(RuntimeFn::FileAttr, Type::Integer, {std::move(number), std::move(attribute)}, loc);
    }
    if (key == "FRE") {
        // FRE(x$) / FRE(n): free memory. The argument only selects which
        // DOS memory pool to report; every form reports PHP's.
        PASIC_CHECK(one("a string or a number"));
        PASIC_TRY(Value v, arg(0));
        if (v.type == Type::Opaque) return make_error(n.args[0]->loc, "type mismatch");
        Value which = Value::of_int(0);
        if (v.type != Type::String) {
            PASIC_TRY(which, to_integer(std::move(v), n.args[0]->loc));
        }
        return emit_call(RuntimeFn::Fre, Type::Integer, {std::move(which)}, loc);
    }
    if (key == "LBOUND" || key == "UBOUND") {
        if (argc != 1 && argc != 2) return arity(n, "an array and an optional dimension");
        auto* a = dynamic_cast<const NameExpr*>(n.args[0].get());
        if (!a || !a->args.empty()) return make_error(n.args[0]->loc, std::format("{} expects an array name", key));
        PASIC_TRY(LValue arr, array_variable(a->name, a->suffix, a->loc, -1));
        Value dim = Value::of_int(1);
        if (argc == 2) {
            PASIC_TRY(dim, integer(1));
        }
        return emit_call(key == "LBOUND" ? RuntimeFn::LBound : RuntimeFn::UBound, Type::Integer,
                         {arr.place.base, dim}, loc);
    }

    // ---- console
    if (key == "INKEY$") {
        PASIC_CHECK(none());
        PASIC_CHECK(require_console(loc, "INKEY$"));
        return emit_call(RuntimeFn::Inkey, Type::String, {}, loc);
    }
    if (key == "INPUT$") {
        if (argc != 1 && argc != 2) return arity(n, "a count and an optional file number");
        PASIC_TRY(Value count, integer(0));
        Value file = Value::of_int(0);
        if (argc == 2) {
            PASIC_TRY(file, integer(1));
        } else {
            PASIC_CHECK(require_console(loc, "INPUT$ from the keyboard"));
        }
        return emit_call(RuntimeFn::InputChars, Type::String, {count, file}, loc);
    }
    if (key == "SEEK" || key == "LOC") {
        PASIC_CHECK(one("a file number"));
        return call1(key == "SEEK" ? RuntimeFn::SeekPosition : RuntimeFn::Loc, Type::Integer, integer(0));
    }
    if (key == "PLAY") {
        PASIC_CHECK(one("a dummy argument"));
        PASIC_CHECK(require_console(loc, "PLAY"));
        return call1(RuntimeFn::PlayCount, Type::Integer, integer(0));
    }
    if (key == "SCREEN") {
        // The function SCREEN(row, col[, attribute]); the statement is elsewhere.
        if (argc < 2 || argc > 3) return arity(n, "a row, a column, and an optional attribute flag");
        PASIC_CHECK(require_console(loc, "SCREEN(row, col)"));
        PASIC_TRY(Value row, integer(0));
        PASIC_TRY(Value col, integer(1));
        Value attribute = Value::of_int(0);
        if (argc == 3) {
            PASIC_TRY(attribute, integer(2));
        }
        return emit_call(RuntimeFn::ScreenAt, Type::Integer, {std::move(row), std::move(col), std::move(attribute)}, loc);
    }
    if (key == "LPOS") {
        PASIC_CHECK(one("a printer number"));
        PASIC_CHECK(require_console(loc, "LPOS"));
        return call1(RuntimeFn::Lpos, Type::Integer, integer(0));
    }
    if (key == "CSRLIN") {
        PASIC_CHECK(none());
        PASIC_CHECK(require_console(loc, "CSRLIN"));
        return emit_call(RuntimeFn::Csrlin, Type::Integer, {}, loc);
    }
    if (key == "POS") {
        PASIC_CHECK(one("a dummy argument"));
        PASIC_CHECK(require_console(loc, "POS"));
        PASIC_CHECK(num(0));
        return emit_call(RuntimeFn::Pos, Type::Integer, {}, loc);
    }
    if (key == "PEEK") {
        PASIC_CHECK(one("an address"));
        PASIC_CHECK(require_console(loc, "PEEK"));
        return call1(RuntimeFn::Peek, Type::Integer, integer(0));
    }
    if (auto r = graphics_function(n)) return std::move(*r);
    if (key == "VARPTR") return varptr(n, false);
    if (key == "VARPTR$") {
        // For DRAW and PLAY: the variable's value, marked (rt::varptr_string).
        PASIC_CHECK(one("a variable"));
        PASIC_TRY(Value v, arg(0));
        if (v.type == Type::String) return emit_call(RuntimeFn::VarptrString, Type::String, {std::move(v)}, loc);
        if (v.type != Type::Integer && v.type != Type::Double && v.type != Type::Bool) {
            return make_error(n.args[0]->loc, "type mismatch");
        }
        if (v.type == Type::Bool) {
            PASIC_TRY(v, to_integer(std::move(v), loc));
        }
        PASIC_TRY(v, convert(std::move(v), Type::Double, loc));
        return emit_call(RuntimeFn::VarptrNumber, Type::String, {std::move(v)}, loc);
    }
    if (key == "VARSEG") return varptr(n, true);
    return make_error(loc, std::format("internal error: intrinsic {}", key));
}

}  // namespace pasic::ir
