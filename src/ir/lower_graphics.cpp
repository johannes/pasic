// Graphics statements and functions (designs/GRAPHICS.md): PSET, PRESET,
// LINE, CIRCLE, PAINT, DRAW, VIEW, WINDOW, PALETTE, PCOPY, graphics GET
// and PUT, SCREEN IMAGE; POINT, PMAP, IMAGE@. All need the graphics
// capability.

module;

#include "common/macros.hpp"

module pasic.ir;

import std;

import :lower;

namespace pasic::ir {

using namespace pasic::ast;

namespace {

// Graphics arrays hold raw bytes: 2 or 4 per integer element, -4 or -8 for
// SINGLE and DOUBLE (RuntimeFn::ArrayBytes).
std::optional<std::int64_t> element_code(const TypeInfo& t) {
    switch (t.type) {
        case Type::Integer: return t.bytes == 4 ? 4 : 2;
        case Type::Double: return t.bytes == 4 ? -4 : -8;
        default: return std::nullopt;
    }
}

}  // namespace

Result<void> Lowerer::graphics_point(const GraphicsPoint& pt, std::vector<Value>& args) {
    PASIC_TRY(Value x, expression_as(*pt.x, Type::Double));
    PASIC_TRY(Value y, expression_as(*pt.y, Type::Double));
    args.push_back(std::move(x));
    args.push_back(std::move(y));
    args.push_back(Value::of_int(pt.step ? 1 : 0));
    return {};
}

Result<void> Lowerer::graphics_statement(const GraphicsStmt& s) {
    const std::string& kw = s.keyword;
    PASIC_CHECK(require_graphics(s.loc, kw));
    auto integer = [&](std::size_t i, std::int64_t fallback) -> Result<Value> {
        if (i >= s.args.size() || !s.args[i]) return Value::of_int(fallback);
        return expression_as(*s.args[i], Type::Integer);
    };
    auto real = [&](std::size_t i, double fallback) -> Result<Value> {
        if (i >= s.args.size() || !s.args[i]) return Value::of_double(fallback);
        return expression_as(*s.args[i], Type::Double);
    };
    auto corners = [&](std::vector<Value>& args) -> Result<void> {
        PASIC_TRY(Value x1, expression_as(*s.first->x, Type::Double));
        PASIC_TRY(Value y1, expression_as(*s.first->y, Type::Double));
        PASIC_TRY(Value x2, expression_as(*s.second->x, Type::Double));
        PASIC_TRY(Value y2, expression_as(*s.second->y, Type::Double));
        args.insert(args.end(), {std::move(x1), std::move(y1), std::move(x2), std::move(y2)});
        return {};
    };
    // The array of GET, PUT, PALETTE USING: the whole array and the key of
    // the first element used.
    auto array_start = [&](std::int64_t& element) -> Result<std::pair<LValue, Value>> {
        auto* n = dynamic_cast<const NameExpr*>(s.array.get());
        if (!n) return make_error(s.array->loc, std::format("{} expects an array", kw));
        PASIC_TRY(LValue arr, array_variable(n->name, n->suffix, n->loc, n->args.empty() ? -1 : static_cast<int>(n->args.size())));
        auto code = element_code(arr.type);
        if (!code) return make_error(s.array->loc, std::format("{} needs a numeric array", kw));
        element = *code;
        Value key = Value::of_int(1);
        if (!n->args.empty()) {
            std::vector<Value> args{arr.place.base};
            for (const auto& a : n->args) {
                PASIC_TRY(Value v, expression_as(*a, Type::Integer));
                args.push_back(std::move(v));
            }
            key = emit_call(RuntimeFn::Index, Type::Integer, std::move(args), n->loc);
        }
        return std::pair{std::move(arr), std::move(key)};
    };

    std::vector<Value> args;
    if (kw == "PSET" || kw == "PRESET") {
        PASIC_CHECK(graphics_point(*s.first, args));
        PASIC_TRY(Value colour, integer(0, -1));
        args.push_back(std::move(colour));
        args.push_back(Value::of_int(kw == "PRESET" ? 1 : 0));
        emit_call_void(RuntimeFn::Pset, std::move(args), s.loc);
    } else if (kw == "LINE") {
        args.push_back(Value::of_int(s.first ? 1 : 0));
        if (s.first) {
            PASIC_CHECK(graphics_point(*s.first, args));
        } else {
            args.insert(args.end(), {Value::of_double(0), Value::of_double(0), Value::of_int(0)});
        }
        PASIC_CHECK(graphics_point(*s.second, args));
        PASIC_TRY(Value colour, integer(0, -1));
        PASIC_TRY(Value style, integer(1, -1));
        args.push_back(std::move(colour));
        args.push_back(Value::of_int(s.option == "B" ? 1 : s.option == "BF" ? 2 : 0));
        args.push_back(std::move(style));
        emit_call_void(RuntimeFn::Line, std::move(args), s.loc);
    } else if (kw == "CIRCLE") {
        constexpr double absent = std::numeric_limits<double>::quiet_NaN();
        PASIC_CHECK(graphics_point(*s.first, args));
        PASIC_TRY(Value radius, real(0, 0));
        PASIC_TRY(Value colour, integer(1, -1));
        PASIC_TRY(Value start, real(2, absent));
        PASIC_TRY(Value end, real(3, absent));
        PASIC_TRY(Value aspect, real(4, absent));
        args.insert(args.end(), {std::move(radius), std::move(colour), std::move(start), std::move(end), std::move(aspect)});
        emit_call_void(RuntimeFn::Circle, std::move(args), s.loc);
    } else if (kw == "PAINT") {
        PASIC_CHECK(graphics_point(*s.first, args));
        // PAINT's second argument is a colour or a tile string.
        Value colour = Value::of_int(-1), tile = Value::of_string("");
        if (!s.args.empty() && s.args[0]) {
            PASIC_TRY(Value v, expression(*s.args[0]));
            if (v.type == Type::String) {
                tile = std::move(v);
            } else {
                PASIC_TRY(colour, convert(std::move(v), Type::Integer, s.args[0]->loc));
            }
        }
        PASIC_TRY(Value border, integer(1, -1));
        // QuickBASIC's background$ (tiling over a tiled area) is accepted
        // and not needed: PAINT stops at the border only.
        args.insert(args.end(), {std::move(colour), std::move(tile), std::move(border)});
        emit_call_void(RuntimeFn::Paint, std::move(args), s.loc);
    } else if (kw == "DRAW") {
        PASIC_TRY(Value commands, expression(*s.args[0]));
        if (commands.type != Type::String) return make_error(s.args[0]->loc, "type mismatch");
        emit_call_void(RuntimeFn::Draw, {std::move(commands)}, s.loc);
    } else if (kw == "VIEW" || kw == "WINDOW") {
        if (!s.first) {
            if (s.screen) return make_error(s.loc, std::format("{} SCREEN expects two corners", kw));
            emit_call_void(kw == "VIEW" ? RuntimeFn::ViewReset : RuntimeFn::WindowReset, {}, s.loc);
            return {};
        }
        args.push_back(Value::of_int(s.screen ? 1 : 0));
        PASIC_CHECK(corners(args));
        if (kw == "VIEW") {
            PASIC_TRY(Value fill, integer(0, -1));
            PASIC_TRY(Value border, integer(1, -1));
            args.push_back(std::move(fill));
            args.push_back(std::move(border));
        }
        emit_call_void(kw == "VIEW" ? RuntimeFn::View : RuntimeFn::Window, std::move(args), s.loc);
    } else if (kw == "PALETTE") {
        if (s.args.empty()) {
            emit_call_void(RuntimeFn::PaletteReset, {}, s.loc);
            return {};
        }
        PASIC_TRY(Value attribute, integer(0, 0));
        PASIC_TRY(Value colour, integer(1, 0));
        emit_call_void(RuntimeFn::Palette, {std::move(attribute), std::move(colour)}, s.loc);
    } else if (kw == "PALETTE USING") {
        std::int64_t element = 0;
        PASIC_TRY(auto start, array_start(element));
        Value bytes = emit_call(RuntimeFn::ArrayBytes, Type::String,
                                {start.first.place.base, std::move(start.second), Value::of_int(element)}, s.loc);
        emit_call_void(RuntimeFn::PaletteUsing, {std::move(bytes), Value::of_int(element)}, s.loc);
    } else if (kw == "PCOPY") {
        PASIC_TRY(Value source, integer(0, 0));
        PASIC_TRY(Value destination, integer(1, 0));
        emit_call_void(RuntimeFn::Pcopy, {std::move(source), std::move(destination)}, s.loc);
    } else if (kw == "GET") {
        PASIC_CHECK(graphics_point(*s.first, args));
        PASIC_CHECK(graphics_point(*s.second, args));
        Value image = keep(emit_call(RuntimeFn::GraphicsGet, Type::String, std::move(args), s.loc), "graphics GET");
        std::int64_t element = 0;
        PASIC_TRY(auto start, array_start(element));
        Value array = start.first.place.base;
        Value fresh = emit_call(RuntimeFn::ArrayFromBytes, Type::Array,
                                {array, std::move(start.second), Value::of_int(element), std::move(image)}, s.loc);
        Instr in(Op::Assign, s.loc);
        in.result = std::move(array);
        in.a = std::move(fresh);
        emit(std::move(in));
    } else if (kw == "PUT") {
        std::vector<Value> point;
        PASIC_CHECK(graphics_point(*s.first, point));
        std::int64_t element = 0;
        PASIC_TRY(auto start, array_start(element));
        Value bytes = emit_call(RuntimeFn::ArrayBytes, Type::String,
                                {start.first.place.base, std::move(start.second), Value::of_int(element)}, s.loc);
        static const std::map<std::string, std::int64_t, std::less<>> verbs{
            {"", 4}, {"PSET", 0}, {"PRESET", 1}, {"AND", 2}, {"OR", 3}, {"XOR", 4}};
        point.push_back(std::move(bytes));
        point.push_back(Value::of_int(verbs.at(s.option)));
        emit_call_void(RuntimeFn::GraphicsPut, std::move(point), s.loc);
    } else if (kw == "SCREEN IMAGE") {
        PASIC_TRY(Value image, expression(*s.args[0]));
        if (image.type != Type::Opaque) return make_error(s.args[0]->loc, "SCREEN IMAGE expects an @ value (a GD image)");
        emit_call_void(RuntimeFn::ScreenImage, {std::move(image)}, s.loc);
    } else {
        return make_error(s.loc, std::format("internal error: graphics statement {}", kw));
    }
    return {};
}

std::optional<Result<Value>> Lowerer::graphics_function(const NameExpr& n) {
    std::string key = to_upper(n.name) + std::string(lexer::suffix_text(n.suffix));
    if (key != "POINT" && key != "PMAP" && key != "IMAGE@") return std::nullopt;
    return [&]() -> Result<Value> {
        PASIC_CHECK(require_graphics(n.loc, key));
        const std::size_t argc = n.args.size();
        for (const auto& a : n.args) {
            if (!a) return make_error(n.loc, std::format("{}: missing argument", key));
        }
        if (key == "IMAGE@") {
            if (argc > 1) return make_error(n.loc, "IMAGE@ expects an optional page number");
            Value page = Value::of_int(-1);
            if (argc == 1) {
                PASIC_TRY(page, expression_as(*n.args[0], Type::Integer));
            }
            return emit_call(RuntimeFn::Image, Type::Opaque, {std::move(page)}, n.loc);
        }
        if (key == "PMAP") {
            if (argc != 2) return make_error(n.loc, "PMAP expects a coordinate and a function number");
            PASIC_TRY(Value v, expression_as(*n.args[0], Type::Double));
            PASIC_TRY(Value f, expression_as(*n.args[1], Type::Integer));
            return emit_call(RuntimeFn::Pmap, Type::Double, {std::move(v), std::move(f)}, n.loc);
        }
        if (argc == 1) {
            PASIC_TRY(Value f, expression_as(*n.args[0], Type::Integer));
            return emit_call(RuntimeFn::PointInfo, Type::Double, {std::move(f)}, n.loc);
        }
        if (argc != 2) return make_error(n.loc, "POINT expects (x, y) or a function number");
        PASIC_TRY(Value x, expression_as(*n.args[0], Type::Double));
        PASIC_TRY(Value y, expression_as(*n.args[1], Type::Double));
        return emit_call(RuntimeFn::Point, Type::Integer, {std::move(x), std::move(y)}, n.loc);
    }();
}

}  // namespace pasic::ir
