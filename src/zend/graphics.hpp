#pragma once
// Graphics capability of the Zend host (designs/GRAPHICS.md): the screen pages
// are GD images of PHP's gd extension, so PHP's image functions work on
// them (IMAGE@) and BASIC draws into PHP's images (SCREEN IMAGE). Part of
// the PHP extension build only.

#include "zend/php_includes.hpp"

import std;
import pasic.runtime;

namespace pasic::zend_host {

// Runtime helpers called by generated code (PASIC\Runtime\pset, ...).
extern const zend_function_entry graphics_functions[];

// MINIT: finds the gd extension and checks that its images have the layout
// PASIC draws into. The capability is offered only if both hold.
void graphics_startup();
bool graphics_capability();
// RSHUTDOWN: releases the screen pages.
void graphics_request_end();

// The request's graphics screen; SCREEN, CLS, COLOR and IPRINT (channel
// -2) go here in a graphics mode. Error 73 without the capability.
runtime::Graphics& graphics();
bool graphics_active();

}  // namespace pasic::zend_host
