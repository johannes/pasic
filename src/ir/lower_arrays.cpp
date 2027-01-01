// PHP array access (designs/PHPARRAYS.md): ITEM, HASITEM%, APPEND, REMOVE,
// ARRAY@, MAP@, TOARRAY@, FROMARRAY.
//
// Reads, writes, tests, and removals are IR operations of their own
// (ItemGet, ItemSet, ItemHas, ItemRemove, ArrayNew), which the Zend backend
// compiles to PHP's array opcodes. TOARRAY@ and FROMARRAY copy between
// BASIC and PHP arrays in the runtime.

module;

#include "common/macros.hpp"


module pasic.ir;

import std;

import :lower;

namespace pasic::ir {

using namespace pasic::ast;
using lexer::Suffix;

namespace {

enum class ArrayFn { None, Item, HasItem, Array, Map, ToArray };

ArrayFn array_fn(const NameExpr& n) {
    if (iequals(n.name, "ITEM")) return ArrayFn::Item;
    if (iequals(n.name, "HASITEM")) return ArrayFn::HasItem;
    if (iequals(n.name, "ARRAY")) return ArrayFn::Array;
    if (iequals(n.name, "MAP")) return ArrayFn::Map;
    if (iequals(n.name, "TOARRAY")) return ArrayFn::ToArray;
    return ArrayFn::None;
}

std::string written(const NameExpr& n) { return to_upper(n.name) + std::string(lexer::suffix_text(n.suffix)); }

}  // namespace

bool Lowerer::is_php_array_function(const NameExpr& n) const {
    if (!n.has_parens || array_fn(n) == ArrayFn::None) return false;
    // An array of that name, declared before, keeps its meaning.
    auto t = type_of(n.name, n.suffix, n.loc);
    if (t && find_array(array_key(n.name, *t))) return false;
    if (n.suffix == Suffix::None) {
        std::string upper = to_upper(n.name) + "()";
        if (declared_.contains(upper) || module_declared_.contains(upper)) return false;
    }
    return true;
}

// A key: a string, an integer, or an opaque value. PHP would truncate a
// double (with a deprecation notice), so that is an error.
Result<Value> Lowerer::item_key(const Expression& e) {
    PASIC_TRY(Value v, expression(e));
    switch (v.type) {
        case Type::Integer:
        case Type::String:
        case Type::Opaque: return v;
        case Type::Bool: return emit_op(Op::BoolToInt, Type::Integer, std::move(v), {}, e.loc);
        case Type::Double: return make_error(e.loc, "a PHP array key is a string or an integer; use CINT for a number");
        default: return make_error(e.loc, "type mismatch");
    }
}

// A value to store in a PHP array: as its PHP value. A record becomes a
// copy of its object, as in `x@ = record`; whole arrays need TOARRAY@.
Result<Value> Lowerer::item_value(const Expression& e, Suffix suffix) {
    if (auto* n = dynamic_cast<const NameExpr*>(&e); n && n->has_parens && n->args.empty() && !is_intrinsic(*n) &&
                                                     !find_procedure(n->name)) {
        return make_error(e.loc, std::format("a BASIC array is not a PHP value; use TOARRAY@({}())", n->name));
    }
    PASIC_TRY(Value v, expression(e));
    if (suffix != Suffix::None && suffix != Suffix::Opaque) {
        PASIC_TRY(Type t, type_of_suffix(suffix, e.loc));
        PASIC_TRY(v, convert(std::move(v), t, e.loc));
    }
    if (v.type == Type::Array) return make_error(e.loc, "type mismatch");
    return convert(std::move(v), Type::Opaque, e.loc);
}

// The container of a read or test: any opaque expression.
Result<Value> Lowerer::item_container(const Expression& e, std::string_view what) {
    PASIC_TRY(Value v, expression(e));
    if (v.type == Type::Opaque) return v;
    if (v.type == Type::String) {
        return make_error(e.loc, std::format("{} needs an array in an @ value; strings are not containers", what));
    }
    return make_error(e.loc, std::format("type mismatch: {} needs an array in an @ value", what));
}

// The container of a write or removal: an @ variable or array element.
// With a path, its subscripts go into hidden variables: the
// backend reads the place once to check it, then writes through it.
Result<Place> Lowerer::item_place(const Expression& e, std::string_view what) {
    PASIC_TRY(LValue lv, lvalue(e));
    if (lv.type.type != Type::Opaque) {
        return make_error(e.loc, std::format("type mismatch: {} needs an @ variable as its container", what));
    }
    lv = stable(std::move(lv));
    return lv.place;
}

Result<std::vector<Arg>> Lowerer::item_keys(const ExprList& list, std::size_t from, std::string_view what,
                                            SourceLocation loc) {
    std::vector<Arg> keys;
    for (std::size_t i = from; i < list.size(); ++i) {
        if (!list[i]) return make_error(loc, std::format("{}: missing key", what));
        PASIC_TRY(Value k, item_key(*list[i]));
        keys.push_back(Arg{std::move(k)});
    }
    return keys;
}

std::optional<Result<Value>> Lowerer::php_array_function(const NameExpr& n) {
    if (!is_php_array_function(n)) return std::nullopt;
    const SourceLocation loc = n.loc;
    const ExprList& args = n.args;
    switch (array_fn(n)) {
        case ArrayFn::Item:
        case ArrayFn::HasItem: {
            bool has = array_fn(n) == ArrayFn::HasItem;
            Type result_type = Type::Integer;
            if (has) {
                if (n.suffix != Suffix::Integer && n.suffix != Suffix::Long) {
                    return make_error(loc, "HASITEM% has the suffix % (-1 or 0)");
                }
            } else {
                if (n.suffix == Suffix::None) {
                    return make_error(loc, "ITEM needs a type suffix for its result (%, &, !, #, $, or @)");
                }
                PASIC_TRY(result_type, type_of_suffix(n.suffix, loc));
            }
            std::string what = has ? "HASITEM%" : "ITEM";
            if (args.size() < 2) return make_error(loc, std::format("{} expects a container and one or more keys", what));
            PASIC_TRY(Value container, item_container(*args[0], what));
            PASIC_TRY(std::vector<Arg> keys, item_keys(args, 1, what, loc));
            Instr in(has ? Op::ItemHas : Op::ItemGet, loc);
            Value raw = new_temp(has ? Type::Bool : Type::Opaque);
            in.result = raw;
            in.a = std::move(container);
            in.args = std::move(keys);
            emit(std::move(in));
            if (has || result_type == Type::Opaque) return raw;
            return emit_call(RuntimeFn::FromPhp, result_type, {std::move(raw), Value::of_int(php_kind(result_type))}, loc);
        }
        case ArrayFn::Array:
        case ArrayFn::Map: {
            bool map = array_fn(n) == ArrayFn::Map;
            if (n.suffix != Suffix::Opaque) return make_error(loc, std::format("{} has the suffix @", written(n)));
            if (map && args.size() % 2 != 0) return make_error(loc, "MAP@ expects pairs of keys and values");
            Instr in(Op::ArrayNew, loc);
            for (std::size_t i = 0; i < args.size(); ++i) {
                if (map && i % 2 == 0) {
                    PASIC_TRY(Value k, item_key(*args[i]));
                    in.args.push_back(Arg{std::move(k)});
                    continue;
                }
                if (!map) in.args.push_back(Arg{Value::none()});
                PASIC_TRY(Value v, item_value(*args[i], Suffix::None));
                in.args.push_back(Arg{std::move(v)});
            }
            Value result = new_temp(Type::Opaque);
            in.result = result;
            emit(std::move(in));
            return result;
        }
        case ArrayFn::ToArray: {
            if (n.suffix != Suffix::Opaque) return make_error(loc, "TOARRAY@ has the suffix @");
            auto* a = args.size() == 1 ? dynamic_cast<const NameExpr*>(args[0].get()) : nullptr;
            if (!a || !a->has_parens || !a->args.empty()) return make_error(loc, "TOARRAY@ expects an array written name()");
            PASIC_TRY(LValue arr, whole_array(*args[0]));
            return emit_call(RuntimeFn::ArrayToPhp, Type::Opaque, {arr.place.base}, loc);
        }
        case ArrayFn::None: break;
    }
    return std::nullopt;
}

// ITEM[suffix](container, key, ...) = value
Result<void> Lowerer::item_assign(const NameExpr& item, const Expression& value, SourceLocation loc) {
    if (item.args.size() < 2) return make_error(item.loc, "ITEM(...) = expects a container and one or more keys");
    PASIC_TRY(Place target, item_place(*item.args[0], "ITEM(...) ="));
    PASIC_TRY(std::vector<Arg> keys, item_keys(item.args, 1, "ITEM", item.loc));
    PASIC_TRY(Value v, item_value(value, item.suffix));
    Instr in(Op::ItemSet, loc);
    in.place = std::move(target);
    in.args = std::move(keys);
    in.a = std::move(v);
    emit(std::move(in));
    return {};
}

// APPEND container [, key ...], value / REMOVE container, key [, key ...] /
// FROMARRAY array(), source
Result<void> Lowerer::php_array_statement(const CommandStmt& s) {
    const std::string& kw = s.keyword;
    for (const auto& a : s.args) {
        if (!a) return make_error(s.loc, std::format("{}: missing argument", kw));
    }
    if (kw == "APPEND" || kw == "REMOVE") {
        bool append = kw == "APPEND";
        if (s.args.size() < 2) {
            return make_error(s.loc, append ? "APPEND expects an @ variable, optional keys, and a value"
                                            : "REMOVE expects an @ variable and one or more keys");
        }
        PASIC_TRY(Place target, item_place(*s.args[0], kw));
        std::size_t key_end = append ? s.args.size() - 1 : s.args.size();
        std::vector<Arg> keys;
        for (std::size_t i = 1; i < key_end; ++i) {
            PASIC_TRY(Value k, item_key(*s.args[i]));
            keys.push_back(Arg{std::move(k)});
        }
        Instr in(append ? Op::ItemSet : Op::ItemRemove, s.loc);
        if (append) {
            keys.push_back(Arg{Value::none()});
            PASIC_TRY(in.a, item_value(*s.args.back(), Suffix::None));
        }
        in.place = std::move(target);
        in.args = std::move(keys);
        emit(std::move(in));
        return {};
    }
    // FROMARRAY: a dynamic array gets the bounds of the source's keys
    // (REDIM); a static one keeps its bounds.
    if (s.args.size() != 2) return make_error(s.loc, "FROMARRAY expects an array written name() and an @ value");
    auto* n = dynamic_cast<const NameExpr*>(s.args[0].get());
    if (!n || !n->has_parens || !n->args.empty()) return make_error(s.args[0]->loc, "FROMARRAY expects an array written name()");
    LValue arr;
    std::optional<ArrayInfo> info;
    if (auto declared = array_variable(n->name, n->suffix, n->loc, -1)) {
        arr = std::move(*declared);
        info = find_array(array_key(n->name, arr.type));
    } else {
        // Not dimensioned yet: FROMARRAY dimensions it, as REDIM would.
        PASIC_TRY(TypeInfo t, type_of(n->name, n->suffix, n->loc));
        std::string key = array_key(n->name, t);
        arrays_[key] = ArrayInfo{t, 1, true};
        arr = LValue{Place{variable_by_key(key, Type::Array, t.type), {}}, t};
        info = arrays_[key];
    }
    if (info && info->dims > 1) return make_error(s.args[0]->loc, "FROMARRAY needs a one-dimensional array");
    bool fixed = info && info->dims == 1 && !info->dynamic;
    PASIC_TRY(Value source, item_container(*s.args[1], "FROMARRAY"));
    PASIC_TRY(Value def, default_value(arr.type, s.loc));
    std::int64_t kind = arr.type.type == Type::Record ? 4 : php_kind(arr.type.type);
    Value fresh = emit_call(RuntimeFn::ArrayFromPhp, Type::Array,
                            {arr.place.base, std::move(source), std::move(def), Value::of_int(kind),
                             Value::of_int(arr.type.length), Value::of_int(fixed ? 1 : 0)},
                            s.loc);
    Instr in(Op::Assign, s.loc);
    in.result = arr.place.base;
    in.a = std::move(fresh);
    emit(std::move(in));
    return {};
}

}  // namespace pasic::ir
