#pragma once
// TYPE records as PHP classes (designs/RECORDCLASSES.md): every TYPE is a final
// class pasic\<Name> extending the internal abstract class PasicRecord, and
// every record is an object of it. Part of the PHP extension build only.

#include "zend/php_includes.hpp"

namespace pasic::zend_host {

// PasicRecord, registered by register_record_class() (MINIT).
extern zend_class_entry* record_base_class;
void register_record_class();

// Runtime helpers called by generated code (PASIC\Runtime\record_*).
extern const zend_function_entry record_functions[];

// The record classes are user classes of one request: their table lives
// from RINIT to RSHUTDOWN.
void records_request_start();
void records_request_end();

// A PASIC record object (of any TYPE).
bool is_record(zval* v);
// A new record of the class of `prototype` (a record), into `out`.
void new_record_like(zval* out, zval* prototype);
// Copies the fields of `value` into the record `target` of the same class;
// false with a TypeError if `value` is not one.
bool assign_record(zval* target, zval* value);

}  // namespace pasic::zend_host
