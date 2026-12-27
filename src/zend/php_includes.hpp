#pragma once
// The PHP headers PASIC's extension code uses. Zend types must not leak into
// the front end, IR, or runtime library; only src/zend/ includes this.

extern "C" {
#include "php.h"
#include "ext/standard/info.h"
#include "zend_compile.h"
#include "zend_exceptions.h"
#include "zend_execute.h"
#include "zend_stream.h"
}
