// PASIC PHP extension: module registration, .bas compilation hook, and the
// PHP host for the runtime library (DESIGN.md sections 3.5 and 20.1).
//
// Integration strategy (open decision #2, minimal version): PASIC hooks
// zend_compile_file and handles files ending in ".bas"; everything else goes
// to the previous handler (normally PHP, or opcache). So `php prog.bas`,
// `include "prog.bas"`, and require/include_once all work.

#include <string_view>

#include "runtime/runtime.hpp"
#include "zend/php_includes.hpp"
#include "zend/zend_backend.hpp"

#define PHP_PASIC_VERSION "0.1.0-dev"

ZEND_BEGIN_MODULE_GLOBALS(pasic)
    pasic::runtime::PrintState* print_state;
ZEND_END_MODULE_GLOBALS(pasic)

ZEND_DECLARE_MODULE_GLOBALS(pasic)
#define PASIC_G(v) ZEND_MODULE_GLOBALS_ACCESSOR(pasic, v)

namespace {

zend_op_array* (*previous_compile_file)(zend_file_handle* file_handle, int type) = nullptr;

bool is_pasic_file(const zend_string* filename) {
    std::string_view name(ZSTR_VAL(filename), ZSTR_LEN(filename));
    if (name.size() < 4) return false;
    std::string_view ext = name.substr(name.size() - 4);
    return ext[0] == '.' && (ext[1] | 0x20) == 'b' && (ext[2] | 0x20) == 'a' && (ext[3] | 0x20) == 's';
}

// Mirrors compile_file()/open_file_for_scanning() in the PHP scanner.
zend_op_array* pasic_compile_file(zend_file_handle* file_handle, int type) {
    if (!file_handle->filename || !is_pasic_file(file_handle->filename)) {
        return previous_compile_file(file_handle, type);
    }
    char* buf = nullptr;
    size_t len = 0;
    if (zend_stream_fixup(file_handle, &buf, &len) == FAILURE) {
        // Still add it to open_files so destroy_file_handle works.
        zend_llist_add_element(&CG(open_files), file_handle);
        file_handle->in_list = 1;
        if (!EG(exception)) {
            zend_message_dispatcher(type == ZEND_REQUIRE ? ZMSG_FAILED_REQUIRE_FOPEN : ZMSG_FAILED_INCLUDE_FOPEN,
                                    ZSTR_VAL(file_handle->filename));
        }
        return nullptr;
    }
    zend_llist_add_element(&CG(open_files), file_handle);
    file_handle->in_list = 1;

    zend_string* path = file_handle->opened_path ? file_handle->opened_path : file_handle->filename;
    return pasic::zend_backend::compile(std::string_view(buf, len), path);
}

// ------------------------------------------------------------- PHP host

class PhpOutput final : public pasic::runtime::OutputSink {
public:
    void write(std::string_view bytes) override { php_output_write(bytes.data(), bytes.size()); }
};

pasic::runtime::PrintState& print_state() { return *PASIC_G(print_state); }

}  // namespace

// --------------------------------------------- runtime helper functions
// Called by generated code (zend_backend.cpp: runtime_function_name).
// They are internal to PASIC and may change without notice.

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_print_string, 0, 1, IS_VOID, 0)
    ZEND_ARG_TYPE_INFO(0, value, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_print_integer, 0, 1, IS_VOID, 0)
    ZEND_ARG_TYPE_INFO(0, value, IS_LONG, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_print_double, 0, 1, IS_VOID, 0)
    ZEND_ARG_TYPE_INFO(0, value, IS_DOUBLE, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_print_void, 0, 0, IS_VOID, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_cint, 0, 1, IS_LONG, 0)
    ZEND_ARG_TYPE_INFO(0, value, IS_DOUBLE, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_pasic_version, 0, 0, IS_STRING, 0)
ZEND_END_ARG_INFO()

static PHP_FUNCTION(pasic_print_string) {
    zend_string* s;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_STR(s)
    ZEND_PARSE_PARAMETERS_END();
    PhpOutput out;
    print_state().print_string(out, std::string_view(ZSTR_VAL(s), ZSTR_LEN(s)));
}

static PHP_FUNCTION(pasic_print_integer) {
    zend_long v;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_LONG(v)
    ZEND_PARSE_PARAMETERS_END();
    PhpOutput out;
    print_state().print_integer(out, v);
}

static PHP_FUNCTION(pasic_print_double) {
    double v;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_DOUBLE(v)
    ZEND_PARSE_PARAMETERS_END();
    PhpOutput out;
    print_state().print_double(out, v);
}

static PHP_FUNCTION(pasic_print_zone) {
    ZEND_PARSE_PARAMETERS_NONE();
    PhpOutput out;
    print_state().zone(out);
}

static PHP_FUNCTION(pasic_print_newline) {
    ZEND_PARSE_PARAMETERS_NONE();
    PhpOutput out;
    print_state().newline(out);
}

static PHP_FUNCTION(pasic_cint) {
    double v;
    ZEND_PARSE_PARAMETERS_START(1, 1)
        Z_PARAM_DOUBLE(v)
    ZEND_PARSE_PARAMETERS_END();
    auto r = pasic::runtime::cint(v);
    if (!r) {
        // TODO(errors): become PASIC runtime error 6 once ON ERROR exists.
        zend_throw_error(zend_ce_arithmetic_error, "Overflow");
        RETURN_THROWS();
    }
    RETURN_LONG(*r);
}

PHP_FUNCTION(pasic_version) {
    ZEND_PARSE_PARAMETERS_NONE();
    RETURN_STRING(PHP_PASIC_VERSION);
}

static const zend_function_entry pasic_functions[] = {
    ZEND_NS_FALIAS("PASIC\\Runtime", print_string, pasic_print_string, arginfo_print_string)
    ZEND_NS_FALIAS("PASIC\\Runtime", print_integer, pasic_print_integer, arginfo_print_integer)
    ZEND_NS_FALIAS("PASIC\\Runtime", print_double, pasic_print_double, arginfo_print_double)
    ZEND_NS_FALIAS("PASIC\\Runtime", print_zone, pasic_print_zone, arginfo_print_void)
    ZEND_NS_FALIAS("PASIC\\Runtime", print_newline, pasic_print_newline, arginfo_print_void)
    ZEND_NS_FALIAS("PASIC\\Runtime", cint, pasic_cint, arginfo_cint)
    PHP_FE(pasic_version, arginfo_pasic_version)
    PHP_FE_END
};

// ------------------------------------------------------------- module

static PHP_GINIT_FUNCTION(pasic) {
#if defined(COMPILE_DL_PASIC) && defined(ZTS)
    ZEND_TSRMLS_CACHE_UPDATE();
#endif
    pasic_globals->print_state = nullptr;
}

static PHP_MINIT_FUNCTION(pasic) {
    previous_compile_file = zend_compile_file;
    zend_compile_file = pasic_compile_file;
    return SUCCESS;
}

static PHP_MSHUTDOWN_FUNCTION(pasic) {
    if (zend_compile_file == pasic_compile_file) zend_compile_file = previous_compile_file;
    return SUCCESS;
}

static PHP_RINIT_FUNCTION(pasic) {
#if defined(COMPILE_DL_PASIC) && defined(ZTS)
    ZEND_TSRMLS_CACHE_UPDATE();
#endif
    PASIC_G(print_state) = new pasic::runtime::PrintState();
    return SUCCESS;
}

static PHP_RSHUTDOWN_FUNCTION(pasic) {
    delete PASIC_G(print_state);
    PASIC_G(print_state) = nullptr;
    return SUCCESS;
}

static PHP_MINFO_FUNCTION(pasic) {
    php_info_print_table_start();
    php_info_print_table_row(2, "PASIC support", "enabled");
    php_info_print_table_row(2, "Version", PHP_PASIC_VERSION);
    php_info_print_table_end();
}

zend_module_entry pasic_module_entry = {
    STANDARD_MODULE_HEADER,
    "pasic",
    pasic_functions,
    PHP_MINIT(pasic),
    PHP_MSHUTDOWN(pasic),
    PHP_RINIT(pasic),
    PHP_RSHUTDOWN(pasic),
    PHP_MINFO(pasic),
    PHP_PASIC_VERSION,
    PHP_MODULE_GLOBALS(pasic),
    PHP_GINIT(pasic),
    nullptr,
    nullptr,
    STANDARD_MODULE_PROPERTIES_EX,
};

#ifdef COMPILE_DL_PASIC
#ifdef ZTS
ZEND_TSRMLS_CACHE_DEFINE()
#endif
ZEND_GET_MODULE(pasic)
#endif
