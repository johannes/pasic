<?php
// PASIC procedures are PHP functions named pasic\<name>: lower case, without
// the type suffix. Their parameters prefer references, are converted to
// their PASIC types on entry, and show in reflection with the return type;
// a second file with the same procedure is an error.
include __DIR__ . "/names_a.inc.bas";
foreach (['pasic\hello', 'pasic\twice', 'pasic\TWICE', 'pasic\twice%', 'pasic\nosuch'] as $name) {
    echo $name, ": ", function_exists($name) ? "exists" : "missing", "\n";
}
foreach (['pasic\twice', 'pasic\hello', 'pasic\both'] as $name) {
    $f = new ReflectionFunction($name);
    $params = array_map(fn($p) => ($p->isPassedByReference() ? '&' : '') . '$' . $p->getName()
        . ($p->canBePassedByValue() ? ' (or a value)' : ''), $f->getParameters());
    echo $f->getName(), "(", implode(", ", $params), "): ", $f->getReturnType(), "\n";
}
echo pasic\twice(21), "\n";          // a value
$n = "7";
echo pasic\twice($n), " ", var_export($n, true), "\n";   // converted to int in place
$d = 3.0;
echo pasic\twice($d), " ", var_export($d, true), "\n";   // an integral double converts
$a = 1; $s = "x";
pasic\both($a, $s);
echo var_export($a, true), " ", var_export($s, true), "\n";
foreach (["seven", 2.5, [1]] as $bad) {
    try {
        pasic\twice($bad);
    } catch (PasicError $e) {
        echo get_class($e), " ", $e->getCode(), ": ", $e->getMessage(), "\n";
    }
}
try {
    pasic\twice();
} catch (ArgumentCountError $e) {
    echo get_class($e), ": ", $e->getMessage(), "\n";
}
echo pasic\twice(n: 4), "\n";        // named argument
try {
    include __DIR__ . "/names_b.inc.bas";
} catch (ParseError $e) {
    echo get_class($e), ": ", str_replace(__DIR__ . "/", "", $e->getMessage()), "\n";
}
pasic\hello("PHP");
