<?php
echo "PHP before\n";
$r = include __DIR__ . '/included.inc.bas';
echo "PHP after, include returned ", var_export($r, true), "\n";
include __DIR__ . '/included.inc.bas';
var_dump(function_exists('PASIC\Runtime\print_string'), pasic_version());
try {
    include __DIR__ . '/compile_error.bas';
} catch (ParseError $e) {
    echo get_class($e), ": ", $e->getMessage(), " at ", basename($e->getFile()), ":", $e->getLine(), "\n";
}
