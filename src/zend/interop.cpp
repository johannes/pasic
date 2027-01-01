// PHP interoperability for the Zend host; see interop.hpp.

#include "zend/interop.hpp"
#include "zend/records.hpp"

#include "SAPI.h"
#include "main/php_streams.h"
#include "zend_interfaces.h"
#include "ext/spl/spl_array.h"

import std;
import pasic.runtime;

extern "C" char** environ;

namespace pasic::zend_host {

zend_class_entry* error_class = nullptr;

namespace {

namespace rt = pasic::runtime;

zend_class_entry* array_class = nullptr;
zend_object_handlers array_handlers;

// Conversion kinds (ir::php_kind); 4 marks record arrays for PasicArray.
enum Kind : zend_long { kInteger = 0, kDouble = 1, kString = 2, kOpaque = 3, kRecord = 4 };

void throw_error(int code, std::string detail = {}) {
    std::string message(rt::error_message(code));
    if (!detail.empty()) message += ": " + detail;
    zend_throw_exception(error_class, message.c_str(), code);
}

std::string_view sv(const zend_string* s) { return {ZSTR_VAL(s), ZSTR_LEN(s)}; }

std::string_view type_label(const zval* v) {
    switch (Z_TYPE_P(v)) {
        case IS_ARRAY: return "an array";
        case IS_OBJECT: return "an object";
        case IS_RESOURCE: return "a resource";
        default: return "a value";
    }
}

// Converts `v` to `kind` into `out` (DESIGN.md sections 8.1 and 11): null
// is 0 or ""; booleans are -1 and 0; numeric strings convert to numbers;
// doubles become integers only when that is exact; arrays, objects, and
// resources convert only to opaque (objects with __toString also to
// strings). Otherwise throws error 13 and returns false.
bool convert(zval* v, zend_long kind, zval* out) {
    ZVAL_DEREF(v);
    if (kind == kOpaque) {
        ZVAL_COPY(out, v);
        return true;
    }
    auto mismatch = [&](std::string_view why) {
        throw_error(13, std::string(why));
        return false;
    };
    auto from_double = [&](double d) {
        if (kind == kDouble) {
            ZVAL_DOUBLE(out, d);
            return true;
        }
        if (!std::isfinite(d) || d != std::trunc(d) || d < -9.2233720368547758e18 || d >= 9.2233720368547758e18) {
            return mismatch(std::format("{} is not an integer", d));
        }
        ZVAL_LONG(out, static_cast<zend_long>(d));
        return true;
    };
    switch (Z_TYPE_P(v)) {
        case IS_UNDEF:
        case IS_NULL:
            if (kind == kString) ZVAL_EMPTY_STRING(out);
            else if (kind == kDouble) ZVAL_DOUBLE(out, 0.0);
            else ZVAL_LONG(out, 0);
            return true;
        case IS_FALSE:
        case IS_TRUE: {
            zend_long b = Z_TYPE_P(v) == IS_TRUE ? -1 : 0;
            if (kind == kString) ZVAL_STRING(out, b ? "-1" : "0");
            else if (kind == kDouble) ZVAL_DOUBLE(out, static_cast<double>(b));
            else ZVAL_LONG(out, b);
            return true;
        }
        case IS_LONG:
            if (kind == kString) ZVAL_STR(out, zend_long_to_str(Z_LVAL_P(v)));
            else if (kind == kDouble) ZVAL_DOUBLE(out, static_cast<double>(Z_LVAL_P(v)));
            else ZVAL_LONG(out, Z_LVAL_P(v));
            return true;
        case IS_DOUBLE:
            if (kind == kString) {
                ZVAL_STR(out, zval_get_string_func(v));
                return true;
            }
            return from_double(Z_DVAL_P(v));
        case IS_STRING: {
            if (kind == kString) {
                ZVAL_COPY(out, v);
                return true;
            }
            zend_long l;
            double d;
            switch (is_numeric_string(Z_STRVAL_P(v), Z_STRLEN_P(v), &l, &d, false)) {
                case IS_LONG:
                    if (kind == kDouble) ZVAL_DOUBLE(out, static_cast<double>(l));
                    else ZVAL_LONG(out, l);
                    return true;
                case IS_DOUBLE: return from_double(d);
                default: return mismatch(std::format("\"{}\" is not a number", sv(Z_STR_P(v))));
            }
        }
        case IS_OBJECT:
            if (kind == kString && Z_OBJCE_P(v)->__tostring) {
                zend_string* s = zval_try_get_string_func(v);
                if (!s) return false;
                ZVAL_STR(out, s);
                return true;
            }
            [[fallthrough]];
        default:
            return mismatch(std::format("{} can only be stored in an opaque (@) variable", type_label(v)));
    }
}

// ---------------------------------------------------------------- PasicArray

struct ArrayObject {
    zval ref;  // IS_REFERENCE to the PASIC array: shared with the program's variable
    zend_long kind;
    zend_long length;  // fixed-length strings
    zend_object std;
};

ArrayObject* from_obj(zend_object* obj) {
    return reinterpret_cast<ArrayObject*>(reinterpret_cast<char*>(obj) - XtOffsetOf(ArrayObject, std));
}

zend_object* array_create(zend_class_entry* ce) {
    auto* o = static_cast<ArrayObject*>(zend_object_alloc(sizeof(ArrayObject), ce));
    ZVAL_UNDEF(&o->ref);
    o->kind = kOpaque;
    o->length = 0;
    zend_object_std_init(&o->std, ce);
    object_properties_init(&o->std, ce);
    o->std.handlers = &array_handlers;
    return &o->std;
}

void array_free(zend_object* obj) {
    zval_ptr_dtor(&from_obj(obj)->ref);
    zend_object_std_dtor(obj);
}

HashTable* array_gc(zend_object* obj, zval** table, int* n) {
    *table = &from_obj(obj)->ref;
    *n = 1;
    return zend_std_get_properties(obj);
}

// The PASIC array of `this`: bounds at key 0, elements at 1 + offset.
zval* storage(ArrayObject* o) {
    if (Z_TYPE(o->ref) != IS_REFERENCE) return nullptr;
    zval* arr = Z_REFVAL(o->ref);
    return Z_TYPE_P(arr) == IS_ARRAY ? arr : nullptr;
}

std::vector<zend_long> bounds_of(zval* arr) {
    std::vector<zend_long> out;
    zval* b = zend_hash_index_find(Z_ARRVAL_P(arr), 0);
    if (!b || Z_TYPE_P(b) != IS_ARRAY) return out;
    zval* v;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(b), v) { out.push_back(zval_get_long(v)); }
    ZEND_HASH_FOREACH_END();
    return out;
}

ArrayObject* self(zend_execute_data* execute_data) { return from_obj(Z_OBJ_P(ZEND_THIS)); }

// Key of the element at `subs`, or -1 (and error 9) when out of range.
zend_long element_key(zval* arr, const zval* subs, std::uint32_t count) {
    std::vector<zend_long> b = bounds_of(arr);
    if (b.empty() || b.size() != 2 * count) {
        throw_error(9, std::format("the array has {} dimension{}", b.size() / 2, b.size() == 2 ? "" : "s"));
        return -1;
    }
    zend_long offset = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        zend_long s = zval_get_long(const_cast<zval*>(&subs[i]));
        if (s < b[2 * i] || s > b[2 * i + 1]) {
            throw_error(9);
            return -1;
        }
        offset = offset * (b[2 * i + 1] - b[2 * i] + 1) + (s - b[2 * i]);
    }
    return offset + 1;
}

void get_element(INTERNAL_FUNCTION_PARAMETERS, const zval* subs, std::uint32_t count) {
    ArrayObject* o = self(execute_data);
    zval* arr = storage(o);
    if (!arr) {
        throw_error(9);
        RETURN_THROWS();
    }
    zend_long key = element_key(arr, subs, count);
    if (key < 0) RETURN_THROWS();
    zval* v = zend_hash_index_find(Z_ARRVAL_P(arr), key);
    if (!v) RETURN_NULL();
    RETURN_COPY_DEREF(v);
}

void set_element(INTERNAL_FUNCTION_PARAMETERS, zval* value, const zval* subs, std::uint32_t count) {
    ArrayObject* o = self(execute_data);
    zval* arr = storage(o);
    if (!arr) {
        throw_error(9);
        RETURN_THROWS();
    }
    zend_long key = element_key(arr, subs, count);
    if (key < 0) RETURN_THROWS();
    if (o->kind == kRecord) {
        // Each element is a record object of its own: the fields are copied
        // into it (designs/RECORDCLASSES.md).
        zval* elem = zend_hash_index_find(Z_ARRVAL_P(arr), key);
        if (!elem || !assign_record(elem, value)) RETURN_THROWS();
        return;
    }
    zval converted;
    if (!convert(value, o->kind, &converted)) RETURN_THROWS();
    if (o->kind == kString && o->length > 0) {
        std::string s(Z_STRVAL(converted), Z_STRLEN(converted));
        s.resize(static_cast<std::size_t>(o->length), ' ');
        zval_ptr_dtor(&converted);
        ZVAL_STRINGL(&converted, s.data(), s.size());
    }
    SEPARATE_ARRAY(arr);
    zend_hash_index_update(Z_ARRVAL_P(arr), key, &converted);
}

// PHP array of the elements: [subscript => value], nested per dimension.
// `copy_records`: records are copies (TOARRAY@), else the records
// themselves (PasicArray, which shares the storage).
void build_array(zval* arr, const std::vector<zend_long>& b, std::size_t dim, zend_long& next_key, zval* out,
                 bool copy_records = false) {
    array_init_size(out, static_cast<std::uint32_t>(b[2 * dim + 1] - b[2 * dim] + 1));
    for (zend_long s = b[2 * dim]; s <= b[2 * dim + 1]; ++s) {
        zval item;
        if (2 * (dim + 1) < b.size()) {
            build_array(arr, b, dim + 1, next_key, &item, copy_records);
        } else {
            zval* v = zend_hash_index_find(Z_ARRVAL_P(arr), next_key++);
            if (v && copy_records && is_record(v)) {
                new_record_like(&item, v);
                assign_record(&item, v);
            } else if (v) {
                ZVAL_COPY_DEREF(&item, v);
            } else {
                ZVAL_NULL(&item);
            }
        }
        zend_hash_index_update(Z_ARRVAL_P(out), s, &item);
    }
}

void storage_to_array(zval* arr, zval* out, bool copy_records) {
    std::vector<zend_long> b = arr ? bounds_of(arr) : std::vector<zend_long>{};
    if (b.empty()) {
        array_init(out);
        return;
    }
    zend_long key = 1;
    build_array(arr, b, 0, key, out, copy_records);
}

void to_array(ArrayObject* o, zval* out) { storage_to_array(storage(o), out, false); }

PHP_METHOD(PasicArray, get) {
    zval* subs = nullptr;
    int count = 0;
    ZEND_PARSE_PARAMETERS_START(1, -1)
        Z_PARAM_VARIADIC('+', subs, count)
    ZEND_PARSE_PARAMETERS_END();
    get_element(INTERNAL_FUNCTION_PARAM_PASSTHRU, subs, static_cast<std::uint32_t>(count));
}

PHP_METHOD(PasicArray, set) {
    zval* value;
    zval* subs = nullptr;
    int count = 0;
    ZEND_PARSE_PARAMETERS_START(2, -1)
        Z_PARAM_ZVAL(value)
        Z_PARAM_VARIADIC('+', subs, count)
    ZEND_PARSE_PARAMETERS_END();
    set_element(INTERNAL_FUNCTION_PARAM_PASSTHRU, value, subs, static_cast<std::uint32_t>(count));
}

PHP_METHOD(PasicArray, offsetGet) {
    zval* offset;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_ZVAL(offset)
    ZEND_PARSE_PARAMETERS_END();
    get_element(INTERNAL_FUNCTION_PARAM_PASSTHRU, offset, 1);
}

PHP_METHOD(PasicArray, offsetSet) {
    zval *offset, *value;
    ZEND_PARSE_PARAMETERS_START(2, 2)
        Z_PARAM_ZVAL(offset)
        Z_PARAM_ZVAL(value)
    ZEND_PARSE_PARAMETERS_END();
    if (Z_TYPE_P(offset) == IS_NULL) {
        zend_throw_error(nullptr, "PasicArray: elements cannot be appended; arrays have fixed bounds");
        RETURN_THROWS();
    }
    set_element(INTERNAL_FUNCTION_PARAM_PASSTHRU, value, offset, 1);
}

PHP_METHOD(PasicArray, offsetExists) {
    zval* offset;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_ZVAL(offset)
    ZEND_PARSE_PARAMETERS_END();
    zval* arr = storage(self(execute_data));
    std::vector<zend_long> b = arr ? bounds_of(arr) : std::vector<zend_long>{};
    if (b.size() != 2 || Z_TYPE_P(offset) == IS_NULL) RETURN_FALSE;
    zend_long s = zval_get_long(offset);
    RETURN_BOOL(s >= b[0] && s <= b[1]);
}

PHP_METHOD(PasicArray, offsetUnset) {
    zval* offset;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_ZVAL(offset)
    ZEND_PARSE_PARAMETERS_END();
    zend_throw_error(nullptr, "PasicArray: elements cannot be removed; arrays have fixed bounds");
}

PHP_METHOD(PasicArray, count) {
    ZEND_PARSE_PARAMETERS_NONE();
    zval* arr = storage(self(execute_data));
    RETURN_LONG(arr ? static_cast<zend_long>(zend_hash_num_elements(Z_ARRVAL_P(arr))) - 1 : 0);
}

PHP_METHOD(PasicArray, dimensions) {
    ZEND_PARSE_PARAMETERS_NONE();
    zval* arr = storage(self(execute_data));
    RETURN_LONG(arr ? static_cast<zend_long>(bounds_of(arr).size() / 2) : 0);
}

void bound(INTERNAL_FUNCTION_PARAMETERS, bool upper) {
    zend_long dim = 1;
    ZEND_PARSE_PARAMETERS_START(0, 1)
        Z_PARAM_OPTIONAL
        Z_PARAM_LONG(dim)
    ZEND_PARSE_PARAMETERS_END();
    zval* arr = storage(self(execute_data));
    std::vector<zend_long> b = arr ? bounds_of(arr) : std::vector<zend_long>{};
    if (dim < 1 || static_cast<std::size_t>(2 * dim) > b.size()) {
        throw_error(9);
        RETURN_THROWS();
    }
    RETURN_LONG(b[static_cast<std::size_t>(2 * (dim - 1) + (upper ? 1 : 0))]);
}

PHP_METHOD(PasicArray, lbound) { bound(INTERNAL_FUNCTION_PARAM_PASSTHRU, false); }
PHP_METHOD(PasicArray, ubound) { bound(INTERNAL_FUNCTION_PARAM_PASSTHRU, true); }

PHP_METHOD(PasicArray, toArray) {
    ZEND_PARSE_PARAMETERS_NONE();
    to_array(self(execute_data), return_value);
}

PHP_METHOD(PasicArray, getIterator) {
    ZEND_PARSE_PARAMETERS_NONE();
    zval elements;
    to_array(self(execute_data), &elements);
    object_init_ex(return_value, spl_ce_ArrayIterator);
    zend_call_known_instance_method_with_1_params(spl_ce_ArrayIterator->constructor, Z_OBJ_P(return_value), nullptr,
                                                  &elements);
    zval_ptr_dtor(&elements);
}

PHP_METHOD(PasicArray, __construct) {
    zend_throw_error(nullptr, "PasicArray objects are created by PASIC when it passes an array to PHP");
}

ZEND_BEGIN_ARG_INFO_EX(arginfo_array_construct, 0, 0, 0)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_MASK_EX(arginfo_array_get, 0, 1, MAY_BE_ANY)
    ZEND_ARG_VARIADIC_TYPE_INFO(0, subscripts, IS_LONG, 0)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_set, 0, 2, IS_VOID, 0)
    ZEND_ARG_TYPE_MASK(0, value, MAY_BE_ANY, nullptr)
    ZEND_ARG_VARIADIC_TYPE_INFO(0, subscripts, IS_LONG, 0)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_MASK_EX(arginfo_array_offsetGet, 0, 1, MAY_BE_ANY)
    ZEND_ARG_TYPE_MASK(0, offset, MAY_BE_ANY, nullptr)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_offsetSet, 0, 2, IS_VOID, 0)
    ZEND_ARG_TYPE_MASK(0, offset, MAY_BE_ANY, nullptr)
    ZEND_ARG_TYPE_MASK(0, value, MAY_BE_ANY, nullptr)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_offsetExists, 0, 1, _IS_BOOL, 0)
    ZEND_ARG_TYPE_MASK(0, offset, MAY_BE_ANY, nullptr)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_offsetUnset, 0, 1, IS_VOID, 0)
    ZEND_ARG_TYPE_MASK(0, offset, MAY_BE_ANY, nullptr)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_count, 0, 0, IS_LONG, 0)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_bound, 0, 0, IS_LONG, 0)
    ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, dimension, IS_LONG, 0, "1")
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_toArray, 0, 0, IS_ARRAY, 0)
ZEND_END_ARG_INFO()
ZEND_BEGIN_ARG_WITH_RETURN_OBJ_INFO_EX(arginfo_array_getIterator, 0, 0, Iterator, 0)
ZEND_END_ARG_INFO()

const zend_function_entry array_methods[] = {
    PHP_ME(PasicArray, __construct, arginfo_array_construct, ZEND_ACC_PRIVATE)
    PHP_ME(PasicArray, get, arginfo_array_get, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, set, arginfo_array_set, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, offsetGet, arginfo_array_offsetGet, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, offsetSet, arginfo_array_offsetSet, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, offsetExists, arginfo_array_offsetExists, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, offsetUnset, arginfo_array_offsetUnset, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, count, arginfo_array_count, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, dimensions, arginfo_array_count, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, lbound, arginfo_array_bound, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, ubound, arginfo_array_bound, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, toArray, arginfo_array_toArray, ZEND_ACC_PUBLIC)
    PHP_ME(PasicArray, getIterator, arginfo_array_getIterator, ZEND_ACC_PUBLIC)
    PHP_FE_END
};

// -------------------------------------------------------------- runtime helpers

#define ARGS(...) \
    if (zend_parse_parameters(ZEND_NUM_ARGS(), __VA_ARGS__) == FAILURE) RETURN_THROWS()

PHP_FUNCTION(pasic_rt_from_php) {
    zval* v;
    zend_long kind;
    ARGS("zl", &v, &kind);
    if (!convert(v, kind, return_value)) RETURN_THROWS();
}

PHP_FUNCTION(pasic_rt_php_constant) {
    zend_string* name;
    zend_long kind;
    ARGS("Sl", &name, &kind);
    zval* c = zend_get_constant_ex(name, zend_get_executed_scope(), ZEND_FETCH_CLASS_SILENT);
    if (!c) {
        if (EG(exception)) RETURN_THROWS();
        throw_error(5, std::format("undefined PHP constant \\{}", sv(name)));
        RETURN_THROWS();
    }
    if (!convert(c, kind, return_value)) RETURN_THROWS();
}

// The value of `key` in superglobal `source`, or nullptr when missing.
// `env` receives ENVIRON values.
zval* superglobal_lookup(zend_long source, zend_string* key, zval* env) {
    if (source == 5) {
        char* value = sapi_getenv(ZSTR_VAL(key), ZSTR_LEN(key));
        if (value) {
            ZVAL_STRING(env, value);
            efree(value);
            return env;
        }
        std::string name(sv(key));
        if (const char* v = std::getenv(name.c_str())) {
            ZVAL_STRING(env, v);
            return env;
        }
        return nullptr;
    }
    if (source == 0) {
        zval* v = zend_hash_find(&EG(symbol_table), key);
        if (v && Z_TYPE_P(v) == IS_INDIRECT) v = Z_INDIRECT_P(v);
        return v && Z_TYPE_P(v) != IS_UNDEF ? v : nullptr;
    }
    static constexpr std::array<std::string_view, 5> names{"", "_GET", "_POST", "_COOKIE", "_SERVER"};
    if (source < 1 || source > 4) return nullptr;
    zend_string* name = zend_string_init(names[static_cast<std::size_t>(source)].data(),
                                         names[static_cast<std::size_t>(source)].size(), 0);
    zend_is_auto_global(name);  // $_SERVER and friends are created on first use
    zval* arr = zend_hash_find(&EG(symbol_table), name);
    zend_string_release(name);
    if (!arr) return nullptr;
    if (Z_TYPE_P(arr) == IS_INDIRECT) arr = Z_INDIRECT_P(arr);
    ZVAL_DEREF(arr);
    if (Z_TYPE_P(arr) != IS_ARRAY) return nullptr;
    return zend_symtable_find(Z_ARRVAL_P(arr), key);
}

// GLOBAL$("name"[, default]) and friends (DESIGN.md section 11): a missing
// key or null gives the default (or 0, "", null); so does "" for a number.
PHP_FUNCTION(pasic_rt_superglobal) {
    zend_long source, kind;
    zend_string* key;
    zval* fallback;
    ARGS("lSlz", &source, &key, &kind, &fallback);
    zval env;
    ZVAL_UNDEF(&env);
    zval* v = superglobal_lookup(source, key, &env);
    if (v) ZVAL_DEREF(v);
    bool missing = !v || Z_TYPE_P(v) == IS_NULL ||
                   (kind != kString && kind != kOpaque && Z_TYPE_P(v) == IS_STRING && Z_STRLEN_P(v) == 0);
    bool ok = convert(missing ? fallback : v, kind, return_value);
    zval_ptr_dtor(&env);
    if (!ok) RETURN_THROWS();
}

PHP_FUNCTION(pasic_rt_environ_index) {
    zend_long n;
    ARGS("l", &n);
    if (n < 1) {
        throw_error(5);
        RETURN_THROWS();
    }
    for (char** e = environ; e && *e; ++e) {
        if (--n == 0) RETURN_STRING(*e);
    }
    RETURN_EMPTY_STRING();
}

// COMMAND$: the CLI arguments after the script, separated by spaces; empty
// on other SAPIs. Unlike QuickBASIC, the case is kept.
PHP_FUNCTION(pasic_rt_command) {
    ZEND_PARSE_PARAMETERS_NONE();
    std::string out;
    if (std::string_view(sapi_module.name) == "cli") {
        for (int i = 1; i < SG(request_info).argc; ++i) {
            if (i > 1) out += ' ';
            out += SG(request_info).argv[i];
        }
    }
    RETURN_STRINGL(out.data(), out.size());
}

bool is_absolute(std::string_view path) {
    return path.starts_with('/') || path.starts_with('\\') || path.find("://") != std::string_view::npos ||
           (path.size() > 2 && path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
}

std::string directory_of(std::string_view file) {
    auto slash = file.find_last_of("/\\");
    return slash == std::string_view::npos ? std::string(".") : std::string(file.substr(0, slash));
}

// `name` relative to the directory of `from`, then along include_path.
zend_string* resolve(std::string_view name, std::string_view from) {
    std::string candidate = is_absolute(name) || from.empty() ? std::string(name) : directory_of(from) + "/" + std::string(name);
    zend_string* c = zend_string_init(candidate.data(), candidate.size(), 0);
    zend_string* resolved = zend_resolve_path(c);
    zend_string_release(c);
    if (!resolved && !is_absolute(name)) {
        zend_string* n = zend_string_init(name.data(), name.size(), 0);
        resolved = zend_resolve_path(n);
        zend_string_release(n);
    }
    return resolved;
}

// LOAD "x.php": runs the file once, in the scope of the LOAD statement,
// like require_once. A missing file is error 53.
PHP_FUNCTION(pasic_rt_load_php) {
    zend_string* path;
    ARGS("S", &path);
    const char* current = zend_get_executed_filename();
    zend_string* resolved = resolve(sv(path), current ? std::string_view(current) : std::string_view());
    if (!resolved) {
        throw_error(53, std::string(sv(path)));
        RETURN_THROWS();
    }
    if (zend_hash_exists(&EG(included_files), resolved)) {
        zend_string_release(resolved);
        return;
    }
    zend_file_handle fh;
    zend_stream_init_filename_ex(&fh, resolved);
    zend_op_array* op_array = zend_compile_file(&fh, ZEND_REQUIRE);
    zend_hash_add_empty_element(&EG(included_files), fh.opened_path ? fh.opened_path : resolved);
    zend_destroy_file_handle(&fh);
    zend_string_release(resolved);
    if (!op_array) RETURN_THROWS();
    zval result;
    ZVAL_UNDEF(&result);
    zend_execute(op_array, &result);
    destroy_op_array(op_array);
    efree_size(op_array, sizeof(zend_op_array));
    zval_ptr_dtor(&result);
}

// A PasicArray sharing the storage of the PASIC array passed by reference.
PHP_FUNCTION(pasic_rt_array_object) {
    zval* arr;
    zend_long kind, length;
    ARGS("zll", &arr, &kind, &length);
    object_init_ex(return_value, array_class);
    ArrayObject* o = from_obj(Z_OBJ_P(return_value));
    ZVAL_COPY(&o->ref, arr);  // the reference, not its value
    o->kind = kind;
    o->length = length;
}

// ------------------------------------------------------------------ FOREACH

// The state of a FOREACH over a PHP value: a snapshot of an array with a
// position, or a Traversable's iterator (getIterator() included), with the
// current key and value. Held in a hidden opaque variable of the loop.
struct Iteration {
    zval source;  // the array or the object
    HashPosition pos;
    zend_object_iterator* it;
    bool started;
    zval key;
    zval value;
    zend_object std;
};

zend_class_entry* iteration_class = nullptr;
zend_object_handlers iteration_handlers;

Iteration* iteration_of(zend_object* obj) {
    return reinterpret_cast<Iteration*>(reinterpret_cast<char*>(obj) - XtOffsetOf(Iteration, std));
}

zend_object* iteration_create(zend_class_entry* ce) {
    auto* o = static_cast<Iteration*>(zend_object_alloc(sizeof(Iteration), ce));
    ZVAL_UNDEF(&o->source);
    ZVAL_UNDEF(&o->key);
    ZVAL_UNDEF(&o->value);
    o->pos = 0;
    o->it = nullptr;
    o->started = false;
    zend_object_std_init(&o->std, ce);
    o->std.handlers = &iteration_handlers;
    return &o->std;
}

void iteration_free(zend_object* obj) {
    Iteration* o = iteration_of(obj);
    if (o->it) zend_iterator_dtor(o->it);
    zval_ptr_dtor(&o->source);
    zval_ptr_dtor(&o->key);
    zval_ptr_dtor(&o->value);
    zend_object_std_dtor(obj);
}

HashTable* iteration_gc(zend_object* obj, zval** table, int* n) {
    Iteration* o = iteration_of(obj);
    zend_get_gc_buffer* buf = zend_get_gc_buffer_create();
    zend_get_gc_buffer_add_zval(buf, &o->source);
    zend_get_gc_buffer_add_zval(buf, &o->key);
    zend_get_gc_buffer_add_zval(buf, &o->value);
    if (o->it) zend_get_gc_buffer_add_obj(buf, &o->it->std);
    zend_get_gc_buffer_use(buf, table, n);
    return nullptr;
}

Iteration* iteration_arg(zval* v) {
    ZVAL_DEREF(v);
    if (Z_TYPE_P(v) != IS_OBJECT || Z_OBJCE_P(v) != iteration_class) {
        throw_error(5, "not a FOREACH iteration");
        return nullptr;
    }
    return iteration_of(Z_OBJ_P(v));
}

PHP_FUNCTION(pasic_rt_iter_open) {
    zval* source;
    ARGS("z", &source);
    ZVAL_DEREF(source);
    zend_object_iterator* it = nullptr;
    if (Z_TYPE_P(source) == IS_OBJECT) {
        zend_class_entry* ce = Z_OBJCE_P(source);
        if (!ce->get_iterator) {
            throw_error(13, std::format("an object of class {} cannot be iterated (not Traversable)", sv(ce->name)));
            RETURN_THROWS();
        }
        it = ce->get_iterator(ce, source, 0);
        if (!it || EG(exception)) {
            if (it) zend_iterator_dtor(it);
            if (!EG(exception)) throw_error(13, std::format("an object of class {} cannot be iterated", sv(ce->name)));
            RETURN_THROWS();
        }
        it->index = 0;
        if (it->funcs->rewind) {
            it->funcs->rewind(it);
            if (EG(exception)) {
                zend_iterator_dtor(it);
                RETURN_THROWS();
            }
        }
    } else if (Z_TYPE_P(source) != IS_ARRAY) {
        throw_error(13, Z_TYPE_P(source) == IS_NULL ? std::string("null cannot be iterated")
                                                    : std::format("{} cannot be iterated", zend_zval_type_name(source)));
        RETURN_THROWS();
    }
    object_init_ex(return_value, iteration_class);
    Iteration* o = iteration_of(Z_OBJ_P(return_value));
    ZVAL_COPY(&o->source, source);  // arrays: a snapshot (copy on write)
    o->it = it;
    if (!it) zend_hash_internal_pointer_reset_ex(Z_ARRVAL(o->source), &o->pos);
}

// The source of a FOREACH on FE_RESET_R: arrays and Traversable objects;
// anything else is error 13 (PHP would warn, or walk an object's
// properties).
PHP_FUNCTION(pasic_rt_iter_check) {
    zval* source;
    ARGS("z", &source);
    ZVAL_DEREF(source);
    if (Z_TYPE_P(source) == IS_OBJECT && !Z_OBJCE_P(source)->get_iterator) {
        throw_error(13, std::format("an object of class {} cannot be iterated (not Traversable)", sv(Z_OBJCE_P(source)->name)));
        RETURN_THROWS();
    }
    if (Z_TYPE_P(source) != IS_ARRAY && Z_TYPE_P(source) != IS_OBJECT) {
        throw_error(13, Z_TYPE_P(source) == IS_NULL ? std::string("null cannot be iterated")
                                                    : std::format("{} cannot be iterated", zend_zval_type_name(source)));
        RETURN_THROWS();
    }
    RETURN_COPY(source);
}

// Moves to the next element (the first on the first call): -1 if there is
// one, 0 at the end.
PHP_FUNCTION(pasic_rt_iter_next) {
    zval* arg;
    ARGS("z", &arg);
    Iteration* o = iteration_arg(arg);
    if (!o) RETURN_THROWS();
    zval_ptr_dtor(&o->key);
    zval_ptr_dtor(&o->value);
    ZVAL_UNDEF(&o->key);
    ZVAL_UNDEF(&o->value);
    if (!o->it) {
        HashTable* ht = Z_ARRVAL(o->source);
        if (o->started) zend_hash_move_forward_ex(ht, &o->pos);
        o->started = true;
        zval* data = zend_hash_get_current_data_ex(ht, &o->pos);
        if (!data) RETURN_LONG(0);
        ZVAL_COPY_DEREF(&o->value, data);
        zend_hash_get_current_key_zval_ex(ht, &o->key, &o->pos);
        RETURN_LONG(-1);
    }
    zend_object_iterator* it = o->it;
    if (o->started) {
        it->funcs->move_forward(it);
        if (EG(exception)) RETURN_THROWS();
        ++it->index;
    }
    o->started = true;
    if (it->funcs->valid(it) != SUCCESS) {
        if (EG(exception)) RETURN_THROWS();
        RETURN_LONG(0);
    }
    zval* data = it->funcs->get_current_data(it);
    if (EG(exception)) RETURN_THROWS();
    if (data) ZVAL_COPY_DEREF(&o->value, data);
    else ZVAL_NULL(&o->value);
    if (it->funcs->get_current_key) {
        zval key;
        it->funcs->get_current_key(it, &key);
        if (EG(exception)) {
            zval_ptr_dtor(&key);
            RETURN_THROWS();
        }
        ZVAL_COPY_DEREF(&o->key, &key);
        zval_ptr_dtor(&key);
    } else {
        ZVAL_LONG(&o->key, static_cast<zend_long>(it->index));
    }
    RETURN_LONG(-1);
}

PHP_FUNCTION(pasic_rt_iter_key) {
    zval* arg;
    ARGS("z", &arg);
    Iteration* o = iteration_arg(arg);
    if (!o) RETURN_THROWS();
    if (Z_TYPE(o->key) == IS_UNDEF) RETURN_NULL();
    RETURN_COPY(&o->key);
}

PHP_FUNCTION(pasic_rt_iter_value) {
    zval* arg;
    ARGS("z", &arg);
    Iteration* o = iteration_arg(arg);
    if (!o) RETURN_THROWS();
    if (Z_TYPE(o->value) == IS_UNDEF) RETURN_NULL();
    RETURN_COPY(&o->value);
}

// TOARRAY@(a()): a copy of the PASIC array as a PHP array.
PHP_FUNCTION(pasic_rt_array_to_php) {
    zval* arr;
    ARGS("z", &arr);
    ZVAL_DEREF(arr);
    storage_to_array(Z_TYPE_P(arr) == IS_ARRAY ? arr : nullptr, return_value, true);
}

// FROMARRAY a(), source: (array, source, default, kind, length, fixed) ->
// the new array. A PHP array's integer keys are the subscripts; a
// PasicArray is copied by its subscripts. `fixed` (a static array): the
// bounds stay, the elements that are in the source are replaced, a key
// outside them is error 9. Else the bounds are the smallest and largest
// key; missing elements get the default; an empty source gives an array
// without dimensions, as ERASE.
PHP_FUNCTION(pasic_rt_array_from_php) {
    zval *arr, *source, *def;
    zend_long kind, length;
    bool fixed;
    ARGS("zzzllb", &arr, &source, &def, &kind, &length, &fixed);
    ZVAL_DEREF(arr);
    ZVAL_DEREF(source);
    zval copied;
    ZVAL_UNDEF(&copied);
    if (Z_TYPE_P(source) == IS_OBJECT && Z_OBJCE_P(source) == array_class) {
        to_array(from_obj(Z_OBJ_P(source)), &copied);
        source = &copied;
    }
    if (Z_TYPE_P(source) != IS_ARRAY) {
        throw_error(13, std::format("FROMARRAY needs a PHP array, not {}", type_label(source)));
        RETURN_THROWS();
    }
    HashTable* src = Z_ARRVAL_P(source);
    struct Cleanup {
        zval* z;
        ~Cleanup() { zval_ptr_dtor(z); }
    } cleanup{&copied};

    zend_ulong index;
    zend_string* name;
    zend_long lo = 0, hi = -1;
    bool any = false;
    ZEND_HASH_FOREACH_KEY(src, index, name) {
        if (name) {
            throw_error(9, std::format("FROMARRAY needs integer keys, not \"{}\"", sv(name)));
            RETURN_THROWS();
        }
        auto k = static_cast<zend_long>(index);
        if (!any || k < lo) lo = k;
        if (!any || k > hi) hi = k;
        any = true;
    }
    ZEND_HASH_FOREACH_END();

    // Converts `v` into the element `slot` (a fresh zval, or a record).
    auto put = [&](zval* slot, zval* v, bool fresh) -> bool {
        if (kind == kRecord) {
            if (fresh) new_record_like(slot, def);
            return assign_record(slot, v);
        }
        zval converted;
        if (!convert(v, kind, &converted)) return false;
        if (kind == kString && length > 0) {
            std::string str(Z_STRVAL(converted), Z_STRLEN(converted));
            str.resize(static_cast<std::size_t>(length), ' ');
            zval_ptr_dtor(&converted);
            ZVAL_STRINGL(&converted, str.data(), str.size());
        }
        if (!fresh) zval_ptr_dtor(slot);
        ZVAL_COPY_VALUE(slot, &converted);
        return true;
    };

    if (fixed) {
        std::vector<zend_long> b = Z_TYPE_P(arr) == IS_ARRAY ? bounds_of(arr) : std::vector<zend_long>{};
        if (b.size() != 2) {
            throw_error(9, "FROMARRAY needs a one-dimensional array");
            RETURN_THROWS();
        }
        if (any && (lo < b[0] || hi > b[1])) {
            throw_error(9, std::format("key {} is outside the bounds {} TO {}", lo < b[0] ? lo : hi, b[0], b[1]));
            RETURN_THROWS();
        }
        // Built aside: the VM does not free the result of a call that throws.
        zval out;
        ZVAL_COPY(&out, arr);
        SEPARATE_ARRAY(&out);
        zval* v;
        ZEND_HASH_FOREACH_NUM_KEY_VAL(src, index, v) {
            zval* slot = zend_hash_index_find(Z_ARRVAL(out), static_cast<zend_long>(index) - b[0] + 1);
            if (!slot || !put(slot, v, false)) {
                zval_ptr_dtor(&out);
                RETURN_THROWS();
            }
        }
        ZEND_HASH_FOREACH_END();
        RETURN_COPY_VALUE(&out);
    }

    constexpr zend_long kMax = 16 * 1024 * 1024;
    zval bounds;
    array_init_size(&bounds, any ? 2 : 0);
    if (!any) {
        array_init_size(return_value, 1);
        add_next_index_zval(return_value, &bounds);
        return;
    }
    if (hi - lo + 1 > kMax || hi - lo + 1 <= 0) {
        zval_ptr_dtor(&bounds);
        throw_error(7);
        RETURN_THROWS();
    }
    add_next_index_long(&bounds, lo);
    add_next_index_long(&bounds, hi);
    zval out;
    array_init_size(&out, static_cast<std::uint32_t>(hi - lo + 2));
    add_next_index_zval(&out, &bounds);
    for (zend_long k = lo; k <= hi; ++k) {
        zval elem;
        zval* v = zend_hash_index_find(src, k);
        if (v) {
            if (!put(&elem, v, true)) {
                if (kind == kRecord) zval_ptr_dtor(&elem);
                zval_ptr_dtor(&out);
                RETURN_THROWS();
            }
        } else if (kind == kRecord) {
            new_record_like(&elem, def);
        } else {
            ZVAL_COPY(&elem, def);
        }
        add_next_index_zval(&out, &elem);
    }
    RETURN_COPY_VALUE(&out);
}

ZEND_BEGIN_ARG_INFO_EX(arginfo_any, 0, 0, 0)
    ZEND_ARG_VARIADIC_INFO(0, args)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_INFO_EX(arginfo_array_object, 0, 0, 3)
    ZEND_ARG_INFO(1, array)
    ZEND_ARG_INFO(0, kind)
    ZEND_ARG_INFO(0, length)
ZEND_END_ARG_INFO()

}  // namespace

bool convert_php(zval* v, zend_long kind, zval* out) { return convert(v, kind, out); }

#define INTEROP_ENTRY(name) ZEND_NS_FALIAS("PASIC\\Runtime", name, pasic_rt_##name, arginfo_any)

const zend_function_entry interop_functions[] = {
    INTEROP_ENTRY(from_php) INTEROP_ENTRY(php_constant) INTEROP_ENTRY(superglobal) INTEROP_ENTRY(environ_index)
    INTEROP_ENTRY(command) INTEROP_ENTRY(load_php)
    INTEROP_ENTRY(array_to_php) INTEROP_ENTRY(array_from_php)
    INTEROP_ENTRY(iter_check) INTEROP_ENTRY(iter_open) INTEROP_ENTRY(iter_next) INTEROP_ENTRY(iter_key) INTEROP_ENTRY(iter_value)
    ZEND_NS_FALIAS("PASIC\\Runtime", array_object, pasic_rt_array_object, arginfo_array_object)
    PHP_FE_END
};

void register_interop_classes() {
    zend_class_entry ce;
    INIT_CLASS_ENTRY(ce, "PasicArray", array_methods);
    array_class = zend_register_internal_class_ex(&ce, nullptr);
    array_class->ce_flags |= ZEND_ACC_FINAL | ZEND_ACC_NO_DYNAMIC_PROPERTIES | ZEND_ACC_NOT_SERIALIZABLE;
    array_class->create_object = array_create;
    zend_class_implements(array_class, 3, zend_ce_aggregate, zend_ce_arrayaccess, zend_ce_countable);
    std::memcpy(&array_handlers, zend_get_std_object_handlers(), sizeof(zend_object_handlers));
    array_handlers.offset = XtOffsetOf(ArrayObject, std);
    array_handlers.free_obj = array_free;
    array_handlers.get_gc = array_gc;
    array_handlers.clone_obj = nullptr;

    INIT_CLASS_ENTRY(ce, "PASIC\\Runtime\\Iteration", nullptr);
    iteration_class = zend_register_internal_class_ex(&ce, nullptr);
    iteration_class->ce_flags |= ZEND_ACC_FINAL | ZEND_ACC_NO_DYNAMIC_PROPERTIES | ZEND_ACC_NOT_SERIALIZABLE;
    iteration_class->create_object = iteration_create;
    std::memcpy(&iteration_handlers, zend_get_std_object_handlers(), sizeof(zend_object_handlers));
    iteration_handlers.offset = XtOffsetOf(Iteration, std);
    iteration_handlers.free_obj = iteration_free;
    iteration_handlers.get_gc = iteration_gc;
    iteration_handlers.clone_obj = nullptr;
}

namespace {

std::optional<ir::PhpConstantValue> scalar_constant(const zval* value) {
    switch (Z_TYPE_P(value)) {
        case IS_LONG: return ir::PhpConstantValue{std::int64_t{Z_LVAL_P(value)}};
        case IS_DOUBLE: return ir::PhpConstantValue{Z_DVAL_P(value)};
        case IS_STRING: return ir::PhpConstantValue{std::string(Z_STRVAL_P(value), Z_STRLEN_P(value))};
        case IS_TRUE: return ir::PhpConstantValue{std::int64_t{-1}};
        case IS_FALSE: return ir::PhpConstantValue{std::int64_t{0}};
        default: return std::nullopt;  // null, arrays, enum cases, unevaluated expressions
    }
}

}  // namespace

std::optional<ir::PhpConstantValue> compile_time_constant(std::string_view name) {
    if (CG(compiler_options) & ZEND_COMPILE_NO_PERSISTENT_CONSTANT_SUBSTITUTION) return std::nullopt;
    if (auto sep = name.find("::"); sep != std::string_view::npos) {
        // Constants of internal classes are fixed for the PHP build. User
        // classes may not be loaded yet, or differ between requests.
        std::string_view cls = name.substr(0, sep);
        std::string_view member = name.substr(sep + 2);
        auto* ce = static_cast<zend_class_entry*>(zend_hash_str_find_ptr_lc(CG(class_table), cls.data(), cls.size()));
        if (!ce || ce->type != ZEND_INTERNAL_CLASS) return std::nullopt;
        auto* cc = static_cast<zend_class_constant*>(
            zend_hash_str_find_ptr(CE_CONSTANTS_TABLE(ce), member.data(), member.size()));
        if (!cc || !(ZEND_CLASS_CONST_FLAGS(cc) & ZEND_ACC_PUBLIC) || (ZEND_CLASS_CONST_FLAGS(cc) & ZEND_ACC_DEPRECATED) ||
            (ZEND_CLASS_CONST_FLAGS(cc) & ZEND_CLASS_CONST_IS_CASE)) {
            return std::nullopt;
        }
        return scalar_constant(&cc->value);
    }
    auto* c = static_cast<zend_constant*>(zend_hash_str_find_ptr(EG(zend_constants), name.data(), name.size()));
    if (!c || !(ZEND_CONSTANT_FLAGS(c) & CONST_PERSISTENT) || (ZEND_CONSTANT_FLAGS(c) & CONST_DEPRECATED)) {
        return std::nullopt;
    }
    return scalar_constant(&c->value);
}

SourceReader source_reader() {
    return [](std::string_view name, std::string_view from) -> std::expected<LoadedSource, std::string> {
        zend_string* resolved = resolve(name, from);
        if (!resolved) return std::unexpected(std::string("file not found"));
        LoadedSource out;
        out.path.assign(ZSTR_VAL(resolved), ZSTR_LEN(resolved));
        zend_string_release(resolved);
        php_stream* stream = php_stream_open_wrapper(out.path.c_str(), "rb", 0, nullptr);
        if (!stream) return std::unexpected(std::string("cannot open the file"));
        zend_string* text = php_stream_copy_to_mem(stream, PHP_STREAM_COPY_ALL, 0);
        php_stream_close(stream);
        if (text) {
            out.text.assign(ZSTR_VAL(text), ZSTR_LEN(text));
            zend_string_release(text);
        }
        return out;
    };
}

}  // namespace pasic::zend_host
