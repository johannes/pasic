<?php
// Calling PASIC procedures from PHP. Including a .bas file compiles it (the
// pasic extension handles .bas includes); its SUBs and FUNCTIONs become PHP
// functions in the namespace pasic, named in lower case without the type
// suffix; the suffix of a FUNCTION is its return type (% & int, ! # float,
// $ string), a SUB returns void. Variables are passed by reference, other
// arguments by value; each argument is converted to its parameter's type as
// PASIC converts PHP values (a numeric string to a number, and so on).
//
//   ./pasic-run examples/call_basic.php
include __DIR__ . "/geometry.inc.bas";

pasic\banner("PASIC from PHP");

echo "area: ", pasic\area(3, 4.5), "\n";          // values: PHP passes them by value
echo "label: ", pasic\label(2, 5), "\n";
echo "fib(50): ", pasic\fib(50), "\n";

$w = 2.0;
$h = 3.0;
pasic\grow($w, $h, 1.5);                          // variables: by reference
echo "grown: $w x $h\n";

// The functions are ordinary PHP functions: callbacks, named arguments,
// reflection.
echo "areas: ", implode(", ", array_map('pasic\area', [1, 2, 3], [10, 20, 30])), "\n";
echo "named: ", pasic\area(h: 2, w: 8), "\n";

foreach (['pasic\area', 'pasic\label', 'pasic\fib', 'pasic\grow', 'pasic\banner'] as $name) {
    $f = new ReflectionFunction($name);
    $params = [];
    foreach ($f->getParameters() as $p) {
        $params[] = ($p->isPassedByReference() ? '&' : '') . '$' . $p->getName();
    }
    printf("%s(%s): %s  [%s line %d]\n", $f->getName(), implode(', ', $params), $f->getReturnType(),
        basename($f->getFileName()), $f->getStartLine());
}

echo "fib(\"12\"): ", pasic\fib("12"), "\n";            // converted as PASIC converts PHP values
// A value that does not convert is PASIC's error 13, an exception in PHP.
try {
    pasic\fib("many");
} catch (PasicError $e) {
    echo get_class($e), " ", $e->getCode(), ": ", $e->getMessage(), "\n";
}
