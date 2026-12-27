<?php
// The console capability is limited to the CLI; with pasic.console=off
// (or under any other SAPI) console statements are compile errors.
ini_set('pasic.console', 'off');
try {
    include __DIR__ . '/console_off.inc.bas';
} catch (ParseError $e) {
    echo get_class($e), ": ", $e->getMessage(), "\n";
}
var_dump(function_exists('PASIC\Runtime\cls'));
