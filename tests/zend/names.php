<?php
// PASIC procedures are PHP functions named pasic\<name> (lower case, with
// the type suffix); a second file with the same procedure is an error.
include __DIR__ . "/names_a.inc.bas";
foreach (['pasic\hello', 'pasic\twice%', 'pasic\TWICE%', 'pasic\nosuch'] as $name) {
    echo $name, ": ", function_exists($name) ? "exists" : "missing", "\n";
}
$f = new ReflectionFunction('pasic\twice%');
echo $f->getName(), " ", $f->getNumberOfParameters(), " parameter, by reference: ",
    var_export($f->getParameters()[0]->isPassedByReference(), true), "\n";
try {
    include __DIR__ . "/names_b.inc.bas";
} catch (ParseError $e) {
    echo get_class($e), ": ", str_replace(__DIR__ . "/", "", $e->getMessage()), "\n";
}
pasic\hello("PHP");
