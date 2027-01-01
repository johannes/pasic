// TYPE records as PHP classes (designs/RECORDCLASSES.md): the PasicRecord base
// class, the classes of the TYPEs, and the runtime functions that create,
// copy, and check records. See records.hpp.

#include "zend/records.hpp"

#include "zend/interop.hpp"
#include "zend_interfaces.h"

import std;
import pasic.runtime;

namespace pasic::zend_host {

zend_class_entry* record_base_class = nullptr;

namespace {

namespace rt = pasic::runtime;

zend_object_handlers record_handlers;

// One field of a record class, from its LAYOUT and its property table.
struct Field {
    zend_string* name;    // the property (owned by the class)
    char kind;            // 'i' integer, 'd' double, 's' fixed string, 'r' nested record
    std::int64_t size;    // bytes in files: 2/4, 4/8, the string length; nested: its size
    std::uint32_t offset; // the property slot (OBJ_PROP)
    zend_class_entry* nested = nullptr;
    const struct Layout* inner = nullptr;  // the nested record's layout
};

// Every record class has its own object handlers, which lead to its layout:
// an object finds its layout without a lookup.
struct RecordHandlers {
    zend_object_handlers handlers;
    const struct Layout* layout;
};

struct Layout {
    std::string text;  // the LAYOUT string the class was declared with
    std::vector<Field> fields;
    std::int64_t size = 0;
    RecordHandlers handlers{};
};

// The record classes of this request. PHP destroys user classes at the end
// of every request, and the TYPE's module code declares them again. The
// objects' handlers live in the layouts, and PHP frees the last objects
// after RSHUTDOWN: a request's layouts are freed when the next one starts.
using LayoutMap = std::unordered_map<const zend_class_entry*, Layout>;
thread_local LayoutMap* layouts = nullptr;
thread_local LayoutMap* finished_layouts = nullptr;
thread_local std::unordered_map<std::string, zend_class_entry*>* classes_by_name = nullptr;

void throw_error(int code, std::string detail = {}) {
    std::string message(rt::error_message(code));
    if (!detail.empty()) message += ": " + detail;
    zend_throw_exception(error_class, message.c_str(), code);
}

std::string_view sv(const zend_string* s) { return {ZSTR_VAL(s), ZSTR_LEN(s)}; }

// The last class looked up: records of one TYPE usually come in a row.
thread_local const zend_class_entry* last_class = nullptr;
thread_local const Layout* last_layout = nullptr;

const Layout* layout_of(const zend_class_entry* ce) {
    if (ce == last_class && ce) return last_layout;
    if (!layouts) return nullptr;
    auto it = layouts->find(ce);
    if (it == layouts->end()) return nullptr;
    last_class = ce;
    last_layout = &it->second;
    return last_layout;
}

zend_object* record_clone(zend_object* old);

// The layout of a record object, or nullptr if it is none.
const Layout* layout_of(const zend_object* obj) {
    if (obj->handlers->clone_obj != record_clone) return nullptr;
    return reinterpret_cast<const RecordHandlers*>(obj->handlers)->layout;
}

std::string class_label(const zval* v) {
    if (Z_TYPE_P(v) == IS_OBJECT) return std::format("an object of class {}", sv(Z_OBJCE_P(v)->name));
    return std::string(zend_zval_type_name(v));
}

// A new record of a class with its layout. The nested records are objects
// of their own, held in readonly properties, which C code may initialize
// directly.
zend_object* new_record(zend_class_entry* ce, const Layout& layout) {
    zend_object* obj = zend_objects_new(ce);
    object_properties_init(obj, ce);
    obj->handlers = &layout.handlers.handlers;
    for (const Field& f : layout.fields) {
        if (f.kind != 'r') continue;
        zval* slot = OBJ_PROP(obj, f.offset);
        ZVAL_OBJ(slot, new_record(f.nested, *f.inner));
        Z_PROP_FLAG_P(slot) = 0;
    }
    return obj;
}

// create_object of the record classes: new, PDO, reflection, ...
zend_object* record_create(zend_class_entry* ce) {
    if (const Layout* layout = layout_of(ce)) return new_record(ce, *layout);
    zend_object* obj = zend_objects_new(ce);
    object_properties_init(obj, ce);
    obj->handlers = &record_handlers;
    zend_throw_error(nullptr, "%s: only PASIC TYPEs extend PasicRecord", ZSTR_VAL(ce->name));
    return obj;
}

// clone: a deep copy; the nested records are cloned too.
zend_object* record_clone(zend_object* old) {
    zend_object* obj = zend_objects_clone_obj(old);
    obj->handlers = old->handlers;
    if (const Layout* layout = layout_of(old)) {
        for (const Field& f : layout->fields) {
            if (f.kind != 'r') continue;
            zval* slot = OBJ_PROP(obj, f.offset);
            if (Z_TYPE_P(slot) != IS_OBJECT) continue;
            zend_object* copy = record_clone(Z_OBJ_P(slot));
            zval_ptr_dtor(slot);
            ZVAL_OBJ(slot, copy);
            Z_PROP_FLAG_P(slot) = 0;
        }
    }
    return obj;
}

zval* slot_of(zend_object* obj, const Field& f) {
    zval* v = OBJ_PROP(obj, f.offset);
    ZVAL_DEREF(v);  // PHP code may hold a reference to a numeric field
    return v;
}

// Copies the fields of `src` into `dst`, of the same class; nested records
// into the existing objects.
void copy_fields(zend_object* dst, zend_object* src, const Layout& layout) {
    if (dst == src) return;
    for (const Field& f : layout.fields) {
        zval* d = slot_of(dst, f);
        zval* s = slot_of(src, f);
        if (f.kind == 'r') {
            if (Z_TYPE_P(d) == IS_OBJECT && Z_TYPE_P(s) == IS_OBJECT) {
                copy_fields(Z_OBJ_P(d), Z_OBJ_P(s), *f.inner);
            }
            continue;
        }
        zval tmp;
        ZVAL_COPY(&tmp, s);
        zval_ptr_dtor(d);
        ZVAL_COPY_VALUE(d, &tmp);
    }
}

void swap_fields(zend_object* a, zend_object* b, const Layout& layout) {
    if (a == b) return;
    for (const Field& f : layout.fields) {
        zval* x = slot_of(a, f);
        zval* y = slot_of(b, f);
        if (f.kind == 'r') {
            if (Z_TYPE_P(x) == IS_OBJECT && Z_TYPE_P(y) == IS_OBJECT) {
                swap_fields(Z_OBJ_P(x), Z_OBJ_P(y), *f.inner);
            }
            continue;
        }
        zval tmp;
        ZVAL_COPY_VALUE(&tmp, x);
        ZVAL_COPY_VALUE(x, y);
        ZVAL_COPY_VALUE(y, &tmp);
    }
}

// The record object in `v` if it is one of class `ce` (nullptr: any
// record), else nullptr.
zend_object* record_in(zval* v, const zend_class_entry* ce) {
    ZVAL_DEREF(v);
    if (Z_TYPE_P(v) != IS_OBJECT) return nullptr;
    zend_object* obj = Z_OBJ_P(v);
    if (ce ? obj->ce != ce : !layout_of(obj)) return nullptr;
    return obj;
}

const Field* find_field(const Layout& layout, const zend_string* name) {
    for (const Field& f : layout.fields) {
        if (zend_string_equals(f.name, name)) return &f;
    }
    return nullptr;
}

bool fill(zend_object* obj, HashTable* values);

// Sets one field from PHP: through the typed property (and the fixed-length
// hook) for values; a nested record from a record of its class or an array.
bool set_field(zend_object* obj, const Layout& layout, zend_string* name, zval* value) {
    const Field* f = find_field(layout, name);
    if (!f) {
        zend_throw_error(nullptr, "%s has no field %s", ZSTR_VAL(obj->ce->name), ZSTR_VAL(name));
        return false;
    }
    if (f->kind != 'r') {
        zend_update_property_ex(obj->ce, obj, name, value);
        return !EG(exception);
    }
    ZVAL_DEREF(value);
    zval* slot = slot_of(obj, *f);
    if (Z_TYPE_P(value) == IS_ARRAY) return fill(Z_OBJ_P(slot), Z_ARRVAL_P(value));
    if (zend_object* src = record_in(value, f->nested)) {
        copy_fields(Z_OBJ_P(slot), src, *f->inner);
        return true;
    }
    zend_type_error("%s::$%s must be a %s record or an array, %s given", ZSTR_VAL(obj->ce->name), ZSTR_VAL(name),
                    ZSTR_VAL(f->nested->name), class_label(value).c_str());
    return false;
}

bool fill(zend_object* obj, HashTable* values) {
    const Layout* layout = layout_of(obj);
    if (!layout) return false;
    zend_string* key;
    zend_ulong index;
    zval* v;
    ZEND_HASH_FOREACH_KEY_VAL(values, index, key, v) {
        if (!key) {
            zend_throw_error(nullptr, "%s: fields have names, not number " ZEND_LONG_FMT, ZSTR_VAL(obj->ce->name),
                             static_cast<zend_long>(index));
            return false;
        }
        if (!set_field(obj, *layout, key, v)) return false;
    }
    ZEND_HASH_FOREACH_END();
    return true;
}

void to_array(zend_object* obj, zval* out) {
    const Layout* layout = layout_of(obj);
    array_init_size(out, layout ? static_cast<std::uint32_t>(layout->fields.size()) : 0);
    if (!layout) return;
    for (const Field& f : layout->fields) {
        zval* s = slot_of(obj, f);
        zval v;
        if (f.kind == 'r' && Z_TYPE_P(s) == IS_OBJECT) {
            to_array(Z_OBJ_P(s), &v);
        } else {
            ZVAL_COPY(&v, s);
        }
        zend_hash_add_new(Z_ARRVAL_P(out), f.name, &v);
    }
}

// GET/PUT's image of a record: each field as MKI$/MKL$/MKS$/MKD$ or its
// bytes (DESIGN.md section 14.2).
void encode(zend_object* obj, const Layout& layout, std::string& out) {
    for (const Field& f : layout.fields) {
        zval* s = slot_of(obj, f);
        switch (f.kind) {
            case 'i': out += f.size == 4 ? rt::mkl(zval_get_long(s)) : rt::mki(zval_get_long(s)); break;
            case 'd': out += f.size == 4 ? rt::mks(zval_get_double(s)) : rt::mkd(zval_get_double(s)); break;
            case 's': {
                std::string text = Z_TYPE_P(s) == IS_STRING ? std::string(Z_STRVAL_P(s), Z_STRLEN_P(s)) : std::string();
                text.resize(static_cast<std::size_t>(f.size), ' ');
                out += text;
                break;
            }
            case 'r':
                if (Z_TYPE_P(s) == IS_OBJECT) encode(Z_OBJ_P(s), *f.inner, out);
                break;
        }
    }
}

void decode(zend_object* obj, const Layout& layout, std::string_view& in) {
    for (const Field& f : layout.fields) {
        zval* d = slot_of(obj, f);
        auto n = static_cast<std::size_t>(f.size);
        if (f.kind == 'r') {
            if (Z_TYPE_P(d) == IS_OBJECT) decode(Z_OBJ_P(d), *f.inner, in);
            continue;
        }
        std::string_view part = in.substr(0, n);
        in.remove_prefix(n);
        zval v;
        switch (f.kind) {
            case 'i': ZVAL_LONG(&v, f.size == 4 ? rt::cvl(part) : rt::cvi(part)); break;
            case 'd': ZVAL_DOUBLE(&v, f.size == 4 ? rt::cvs(part) : rt::cvd(part)); break;
            default: ZVAL_STRINGL(&v, part.data(), part.size()); break;
        }
        zval_ptr_dtor(d);
        ZVAL_COPY_VALUE(d, &v);
    }
}

zend_class_entry* lookup(zend_string* name) {
    zend_string* lc = zend_string_tolower(name);
    auto* ce = static_cast<zend_class_entry*>(zend_hash_find_ptr(EG(class_table), lc));
    zend_string_release(lc);
    return ce;
}

// "name:i2,name:s20,name:@Nested" -> fields with their properties.
bool parse_layout(zend_class_entry* ce, std::string_view text, Layout& out) {
    out.text = std::string(text);
    while (!text.empty()) {
        std::size_t comma = text.find(',');
        std::string_view item = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        std::size_t colon = item.find(':');
        if (colon == std::string_view::npos || colon + 1 >= item.size()) return false;
        std::string_view name = item.substr(0, colon), type = item.substr(colon + 1);
        auto* info = static_cast<zend_property_info*>(zend_hash_str_find_ptr(&ce->properties_info, name.data(), name.size()));
        if (!info) return false;
        Field f{info->name, type[0], 0, info->offset};
        if (f.kind == '@') {
            std::string nested = "pasic\\" + std::string(type.substr(1));
            zend_string* full = zend_string_init(nested.data(), nested.size(), 0);
            f.nested = lookup(full);
            zend_string_release(full);
            const Layout* inner = f.nested ? layout_of(f.nested) : nullptr;
            if (!inner) return false;
            f.kind = 'r';
            f.inner = inner;
            f.size = inner->size;
        } else {
            std::int64_t n = 0;
            for (char c : type.substr(1)) n = n * 10 + (c - '0');
            f.size = n;
        }
        out.size += f.size;
        out.fields.push_back(f);
    }
    return true;
}

// The PHP declaration of a TYPE's class, on the TYPE's line.
std::string class_source(std::string_view short_name, std::string_view layout, zend_long line) {
    std::string src = "namespace pasic;";
    for (zend_long i = 1; i < line; ++i) src += '\n';
    src += std::format("final class {} extends \\PasicRecord {{ private const LAYOUT = '{}';", short_name, layout);
    std::string_view rest = layout;
    while (!rest.empty()) {
        std::size_t comma = rest.find(',');
        std::string_view item = rest.substr(0, comma);
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        std::size_t colon = item.find(':');
        std::string_view name = item.substr(0, colon), type = item.substr(colon + 1);
        switch (type[0]) {
            case 'i': src += std::format(" public int ${} = 0;", name); break;
            case 'd': src += std::format(" public float ${} = 0.0;", name); break;
            case 's': {
                // A STRING * n field always has n bytes: PASIC pads and
                // cuts, and so does the hook for PHP's writes. A new one
                // has n NUL bytes, as in QuickBASIC.
                std::string_view n = type.substr(1);
                std::string nul;
                for (std::int64_t i = 0, count = std::stoll(std::string(n)); i < count; ++i) nul += "\\0";
                src += std::format(" public string ${} = \"{}\" {{ set => \\str_pad(\\substr($value, 0, {}), {}); }}", name, nul, n, n);
                break;
            }
            case '@': src += std::format(" public readonly {} ${};", type.substr(1), name); break;
        }
    }
    src += " }";
    return src;
}

// The class of a record by its PHP name, cached for the request.
zend_class_entry* class_named(zend_string* name) {
    if (!classes_by_name) return nullptr;
    std::string key(sv(name));
    if (auto it = classes_by_name->find(key); it != classes_by_name->end()) return it->second;
    zend_class_entry* ce = lookup(name);
    if (ce && layout_of(ce)) classes_by_name->emplace(std::move(key), ce);
    return ce && layout_of(ce) ? ce : nullptr;
}

zend_object* self(zend_execute_data* execute_data) { return Z_OBJ_P(ZEND_THIS); }

// unset() of a field: every record always has all its fields (PHP would
// leave a typed property uninitialized).
void record_unset_property(zend_object* obj, zend_string* name, void** cache_slot) {
    (void)cache_slot;
    zend_throw_error(nullptr, "%s: field %s cannot be removed", ZSTR_VAL(obj->ce->name), ZSTR_VAL(name));
}

}  // namespace

bool is_record(zval* v) { return record_in(v, nullptr) != nullptr; }

void new_record_like(zval* out, zval* prototype) {
    ZVAL_DEREF(prototype);
    zend_object* proto = Z_OBJ_P(prototype);
    ZVAL_OBJ(out, new_record(proto->ce, *layout_of(proto)));
}

bool assign_record(zval* target, zval* value) {
    zend_object* dst = record_in(target, nullptr);
    zend_object* src = dst ? record_in(value, dst->ce) : nullptr;
    if (!src) {
        zend_type_error("a %s record is expected, %s given", dst ? ZSTR_VAL(dst->ce->name) : "PASIC",
                        class_label(value).c_str());
        return false;
    }
    copy_fields(dst, src, *layout_of(dst));
    return true;
}

void records_request_start() {
    last_class = nullptr;
    last_layout = nullptr;
    delete finished_layouts;
    finished_layouts = nullptr;
    layouts = new LayoutMap();
    classes_by_name = new std::unordered_map<std::string, zend_class_entry*>();
}

void records_request_end() {
    last_class = nullptr;
    last_layout = nullptr;
    delete finished_layouts;
    finished_layouts = layouts;
    layouts = nullptr;
    delete classes_by_name;
    classes_by_name = nullptr;
}

// ------------------------------------------------------------ PasicRecord

namespace {

PHP_METHOD(PasicRecord, __construct) {
    zval* args;
    std::uint32_t argc = 0;
    HashTable* named = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, -1)
        Z_PARAM_VARIADIC_WITH_NAMED(args, argc, named)
    ZEND_PARSE_PARAMETERS_END();
    (void)args;
    zend_object* obj = self(execute_data);
    if (argc) {
        zend_throw_error(nullptr, "%s takes its fields by name: new %s(field: value, ...)", ZSTR_VAL(obj->ce->name),
                         ZSTR_VAL(obj->ce->name));
        RETURN_THROWS();
    }
    if (named && !fill(obj, named)) RETURN_THROWS();
}

PHP_METHOD(PasicRecord, copyFrom) {
    zval* other;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_OBJECT_OF_CLASS(other, record_base_class)
    ZEND_PARSE_PARAMETERS_END();
    zval me;
    ZVAL_OBJ(&me, self(execute_data));
    if (!assign_record(&me, other)) RETURN_THROWS();
}

PHP_METHOD(PasicRecord, toArray) {
    ZEND_PARSE_PARAMETERS_NONE();
    to_array(self(execute_data), return_value);
}

PHP_METHOD(PasicRecord, fromArray) {
    HashTable* values;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_ARRAY_HT(values)
    ZEND_PARSE_PARAMETERS_END();
    zend_class_entry* ce = zend_get_called_scope(execute_data);
    if (!ce || !layout_of(ce)) {
        zend_throw_error(nullptr, "PasicRecord::fromArray() needs the class of a TYPE: pasic\\Name::fromArray()");
        RETURN_THROWS();
    }
    if (object_init_ex(return_value, ce) != SUCCESS) RETURN_THROWS();
    if (!fill(Z_OBJ_P(return_value), values)) RETURN_THROWS();
}

PHP_METHOD(PasicRecord, toBytes) {
    ZEND_PARSE_PARAMETERS_NONE();
    zend_object* obj = self(execute_data);
    std::string out;
    try {
        encode(obj, *layout_of(obj), out);
    } catch (const rt::BasicError& e) {
        throw_error(e.code, e.detail);
        RETURN_THROWS();
    }
    RETURN_STRINGL(out.data(), out.size());
}

PHP_METHOD(PasicRecord, fromBytes) {
    zend_string* bytes;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(bytes)
    ZEND_PARSE_PARAMETERS_END();
    zend_object* obj = self(execute_data);
    const Layout& layout = *layout_of(obj);
    if (static_cast<std::int64_t>(ZSTR_LEN(bytes)) != layout.size) {
        std::string why = std::format("must be {} bytes long for {}, not {}", layout.size, sv(obj->ce->name), ZSTR_LEN(bytes));
        zend_argument_value_error(1, "%s", why.c_str());
        RETURN_THROWS();
    }
    std::string_view in = sv(bytes);
    decode(obj, layout, in);
}

PHP_METHOD(PasicRecord, size) {
    ZEND_PARSE_PARAMETERS_NONE();
    zend_class_entry* ce = zend_get_called_scope(execute_data);
    const Layout* layout = ce ? layout_of(ce) : nullptr;
    if (!layout) {
        zend_throw_error(nullptr, "PasicRecord::size() needs the class of a TYPE: pasic\\Name::size()");
        RETURN_THROWS();
    }
    RETURN_LONG(layout->size);
}

PHP_METHOD(PasicRecord, __set) {
    zend_string* name;
    zval* value;
    ZEND_PARSE_PARAMETERS_START(2, 2)
        Z_PARAM_STR(name)
        Z_PARAM_ZVAL(value)
    ZEND_PARSE_PARAMETERS_END();
    (void)value;
    zend_throw_error(nullptr, "%s has no field %s", ZSTR_VAL(self(execute_data)->ce->name), ZSTR_VAL(name));
}

ZEND_BEGIN_ARG_INFO_EX(arginfo_record_construct, 0, 0, 0)
    ZEND_ARG_VARIADIC_TYPE_INFO(0, fields, IS_MIXED, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_copy_from, 0, 1, IS_VOID, 0)
    ZEND_ARG_OBJ_INFO(0, other, PasicRecord, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_to_array, 0, 0, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_from_array, 0, 1, IS_STATIC, 0)
    ZEND_ARG_TYPE_INFO(0, fields, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_to_bytes, 0, 0, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_from_bytes, 0, 1, IS_VOID, 0)
    ZEND_ARG_TYPE_INFO(0, bytes, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_size, 0, 0, IS_LONG, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_record_set, 0, 2, IS_VOID, 0)
    ZEND_ARG_TYPE_INFO(0, name, IS_STRING, 0)
    ZEND_ARG_TYPE_INFO(0, value, IS_MIXED, 0)
ZEND_END_ARG_INFO()

const zend_function_entry record_methods[] = {
    PHP_ME(PasicRecord, __construct, arginfo_record_construct, ZEND_ACC_PUBLIC)
    PHP_ME(PasicRecord, copyFrom, arginfo_record_copy_from, ZEND_ACC_PUBLIC)
    PHP_ME(PasicRecord, toArray, arginfo_record_to_array, ZEND_ACC_PUBLIC)
    PHP_ME(PasicRecord, fromArray, arginfo_record_from_array, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_ME(PasicRecord, toBytes, arginfo_record_to_bytes, ZEND_ACC_PUBLIC)
    PHP_ME(PasicRecord, fromBytes, arginfo_record_from_bytes, ZEND_ACC_PUBLIC)
    PHP_ME(PasicRecord, size, arginfo_record_size, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_ME(PasicRecord, __set, arginfo_record_set, ZEND_ACC_PUBLIC)
    PHP_FE_END
};

// ------------------------------------------------------- runtime functions

#define ARGS(...) \
    if (zend_parse_parameters(ZEND_NUM_ARGS(), __VA_ARGS__) == FAILURE) RETURN_THROWS()

// (class, layout, line, file): declares the class of a TYPE when the module
// starts, or checks that the class of that name has the same layout.
zend_long frameless_base();

PHP_FUNCTION(pasic_rt_record_class) {
    zend_string *name, *layout, *file;
    zend_long line, frameless = -1;
    ARGS("SSlS|l", &name, &layout, &line, &file, &frameless);
    if (!layouts) return;
    if (frameless != frameless_base()) {
        // The code calls frameless handlers by their index in PHP's table,
        // which depends on the extensions loaded before PASIC.
        zend_throw_error(nullptr, "PASIC: %s was compiled with other PHP extensions loaded (clear the opcache file cache)",
                         ZSTR_VAL(file));
        RETURN_THROWS();
    }
    if (zend_class_entry* existing = lookup(name)) {
        const Layout* known = layout_of(existing);
        if (known && known->text == sv(layout)) return;
        const char* where = existing->type == ZEND_USER_CLASS && existing->info.user.filename
                                ? ZSTR_VAL(existing->info.user.filename)
                                : "PHP";
        std::string_view type = sv(name).substr(sv(name).rfind('\\') + 1);
        throw_error(10, std::format("TYPE {} in {} on line {} differs from the class {} of {}", type, sv(file), line,
                                    sv(existing->name), where));
        RETURN_THROWS();
    }
    std::string_view full = sv(name);
    std::string_view short_name = full.substr(full.rfind('\\') + 1);
    std::string src = class_source(short_name, sv(layout), line);
    zend_string* code = zend_string_init(src.data(), src.size(), 0);
    std::string filename(sv(file));
    zend_op_array* op_array = zend_compile_string(code, filename.c_str(), ZEND_COMPILE_POSITION_AFTER_OPEN_TAG);
    zend_string_release(code);
    if (!op_array) RETURN_THROWS();
    zval result;
    ZVAL_UNDEF(&result);
    zend_execute(op_array, &result);
    destroy_op_array(op_array);
    efree_size(op_array, sizeof(zend_op_array));
    zval_ptr_dtor(&result);
    if (EG(exception)) RETURN_THROWS();
    zend_class_entry* ce = lookup(name);
    Layout parsed;
    if (!ce || !parse_layout(ce, sv(layout), parsed)) {
        zend_throw_error(nullptr, "PASIC: cannot declare the class of TYPE %s", ZSTR_VAL(name));
        RETURN_THROWS();
    }
    auto [it, added] = layouts->emplace(ce, std::move(parsed));
    std::memcpy(&it->second.handlers.handlers, &record_handlers, sizeof(zend_object_handlers));
    it->second.handlers.layout = &it->second;
}

// (spec, class) -> a new record of the class.
PHP_FUNCTION(pasic_rt_record_new) {
    zend_string *spec, *name;
    ZEND_PARSE_PARAMETERS_START(2, 2)
        Z_PARAM_STR(spec)
        Z_PARAM_STR(name)
    ZEND_PARSE_PARAMETERS_END();
    (void)spec;
    zend_class_entry* ce = class_named(name);
    if (!ce) {
        zend_throw_error(nullptr, "PASIC: the class of TYPE %s is not declared", ZSTR_VAL(name));
        RETURN_THROWS();
    }
    object_init_ex(return_value, ce);
}

// The record operations of compiled code. Each has a frameless variant
// (PHP 8.4's FRAMELESS_ICALL opcodes, which call without a frame), that the
// backend uses; the ordinary function is for anything else that calls it.

// (record, record): copies the fields of the second into the first.
void record_assign_impl(zval* target, zval* value) {
    zend_object* dst = record_in(target, nullptr);
    zend_object* src = dst ? record_in(value, dst->ce) : nullptr;
    if (!src) {
        throw_error(13, std::format("a record is {}", class_label(dst ? value : target)));
        return;
    }
    copy_fields(dst, src, *layout_of(dst));
}

void record_swap_impl(zval* a, zval* b) {
    zend_object* x = record_in(a, nullptr);
    zend_object* y = x ? record_in(b, x->ce) : nullptr;
    if (!y) {
        throw_error(13, std::format("a record is {}", class_label(x ? b : a)));
        return;
    }
    swap_fields(x, y, *layout_of(x));
}

// (record) -> a copy, for an opaque variable.
void record_to_php_impl(zval* return_value, zval* rec) {
    zend_object* obj = record_in(rec, nullptr);
    if (!obj) {
        throw_error(13, std::format("a record is {}", class_label(rec)));
        return;
    }
    RETURN_OBJ(record_clone(obj));
}

// (record, value, class): copies the fields of a record object of the
// record's class.
void record_from_php_impl(zval* target, zval* value, zval* name) {
    zend_object* dst = record_in(target, nullptr);
    zend_object* src = dst ? record_in(value, dst->ce) : nullptr;
    if (!src) {
        throw_error(13, std::format("expected a {} record, not {}",
                                    Z_TYPE_P(name) == IS_STRING ? sv(Z_STR_P(name)) : "", class_label(value)));
        return;
    }
    copy_fields(dst, src, *layout_of(dst));
}

// (value, class): a record parameter must get a record of its class.
void record_check_impl(zval* value, zval* name) {
    if (Z_TYPE_P(name) != IS_STRING) {
        zend_wrong_parameter_type_error(2, Z_EXPECTED_STRING, name);
        return;
    }
    zend_class_entry* ce = class_named(Z_STR_P(name));
    if (ce && record_in(value, ce)) return;
    throw_error(13, std::format("expected a {} record, not {}", sv(Z_STR_P(name)), class_label(value)));
}

PHP_FUNCTION(pasic_rt_record_assign) {
    zval *target, *value;
    ARGS("zz", &target, &value);
    record_assign_impl(target, value);
}
ZEND_FRAMELESS_FUNCTION(record_assign, 2) {
    (void)return_value;
    record_assign_impl(arg1, arg2);
}

PHP_FUNCTION(pasic_rt_record_swap) {
    zval *a, *b;
    ARGS("zz", &a, &b);
    record_swap_impl(a, b);
}
ZEND_FRAMELESS_FUNCTION(record_swap, 2) {
    (void)return_value;
    record_swap_impl(arg1, arg2);
}

PHP_FUNCTION(pasic_rt_record_to_php) {
    zval* rec;
    ARGS("z", &rec);
    record_to_php_impl(return_value, rec);
}
ZEND_FRAMELESS_FUNCTION(record_to_php, 1) { record_to_php_impl(return_value, arg1); }

PHP_FUNCTION(pasic_rt_record_from_php) {
    zval *target, *value, *name;
    ARGS("zzz", &target, &value, &name);
    record_from_php_impl(target, value, name);
}
ZEND_FRAMELESS_FUNCTION(record_from_php, 3) {
    (void)return_value;
    record_from_php_impl(arg1, arg2, arg3);
}

PHP_FUNCTION(pasic_rt_record_check) {
    zval *value, *name;
    ARGS("zz", &value, &name);
    record_check_impl(value, name);
}
ZEND_FRAMELESS_FUNCTION(record_check, 2) {
    (void)return_value;
    record_check_impl(arg1, arg2);
}

#define FRAMELESS(name, n)                                                                       \
    const zend_frameless_function_info frameless_##name[] = {                                   \
        {reinterpret_cast<void*>(ZEND_FRAMELESS_FUNCTION_NAME(name, n)), n}, {nullptr, 0}};
FRAMELESS(record_assign, 2)
FRAMELESS(record_swap, 2)
FRAMELESS(record_to_php, 1)
FRAMELESS(record_from_php, 3)
FRAMELESS(record_check, 2)
#undef FRAMELESS

// Index of record_assign's frameless handler in PHP's table (which ends
// with nullptr), or -1. The backend compiles this into RecordClass calls.
zend_long frameless_base() {
    void* handler = frameless_record_assign[0].handler;
    for (zend_long i = 0; zend_flf_handlers && zend_flf_handlers[i]; ++i) {
        if (zend_flf_handlers[i] == handler) return i;
    }
    return -1;
}

ZEND_BEGIN_ARG_INFO_EX(arginfo_any, 0, 0, 0)
    ZEND_ARG_VARIADIC_INFO(0, args)
ZEND_END_ARG_INFO()

}  // namespace

#define RECORD_ENTRY(name) ZEND_NS_FALIAS("PASIC\\Runtime", name, pasic_rt_##name, arginfo_any)
#define FRAMELESS_ENTRY(name) \
    ZEND_RAW_FENTRY(ZEND_NS_NAME("PASIC\\Runtime", #name), zif_pasic_rt_##name, arginfo_any, 0, frameless_##name, nullptr)

const zend_function_entry record_functions[] = {
    RECORD_ENTRY(record_class) RECORD_ENTRY(record_new) FRAMELESS_ENTRY(record_assign) FRAMELESS_ENTRY(record_swap)
    FRAMELESS_ENTRY(record_to_php) FRAMELESS_ENTRY(record_from_php) FRAMELESS_ENTRY(record_check)
    PHP_FE_END
};

void register_record_class() {
    zend_class_entry ce;
    INIT_CLASS_ENTRY(ce, "PasicRecord", record_methods);
    record_base_class = zend_register_internal_class_ex(&ce, nullptr);
    record_base_class->ce_flags |= ZEND_ACC_EXPLICIT_ABSTRACT_CLASS;
    record_base_class->create_object = record_create;
    std::memcpy(&record_handlers, zend_get_std_object_handlers(), sizeof(zend_object_handlers));
    record_handlers.clone_obj = record_clone;
    record_handlers.unset_property = record_unset_property;
}

}  // namespace pasic::zend_host
