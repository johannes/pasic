#pragma once
// PHP interoperability for the Zend host (DESIGN.md sections 6.2, 8, 9, 11,
// 12.1, 16): value conversion, PHP constants, superglobals, LOAD, and the
// PasicArray class. Part of the PHP extension build only.

#include "zend/php_includes.hpp"

import std;
import pasic.ir;

namespace pasic::zend_host {

// PasicError, registered by the module; interop errors are thrown as it.
extern zend_class_entry* error_class;

// Converts a PHP value to an ir::php_kind (0 integer, 1 double, 2 string,
// 3 opaque) by the PHP call result rules (DESIGN.md section 8.1); false
// with error 13 thrown if it does not convert.
bool convert_php(zval* v, zend_long kind, zval* out);
// Registers PasicArray (MINIT).
void register_interop_classes();

// Runtime helpers called by generated code (PASIC\Runtime\...).
extern const zend_function_entry interop_functions[];

// The value of a PHP constant that is fixed for this PHP build, for
// folding `CONST X = \NAME` at compile time; nullopt otherwise.
std::optional<ir::PhpConstantValue> compile_time_constant(std::string_view name);

// Reads LOAD "x.bas" files through PHP streams: relative to the loading
// file, then along include_path.
SourceReader source_reader();

}  // namespace pasic::zend_host
