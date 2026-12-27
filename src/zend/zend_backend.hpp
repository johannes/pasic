#pragma once
// Zend backend (DESIGN.md section 3.4): translates IR into a zend_op_array.
// Part of the PHP extension build only.


#include "zend/php_includes.hpp"

import std;
import pasic.ir;

namespace pasic::zend_backend {

// PHP function names of the runtime helpers the backend calls.
std::string runtime_function_name(ir::RuntimeFn fn);

// Compiles PASIC source into an op_array for the file `path`; `reader`
// reads files for LOAD "x.bas". On compile errors, throws a PHP ParseError
// (with file and line) and returns nullptr.
zend_op_array* compile(std::string_view source, zend_string* path, const ir::LowerOptions& options, SourceReader reader);

}  // namespace pasic::zend_backend
