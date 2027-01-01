<?php
// TYPEs are PHP classes (designs/RECORDCLASSES.md): pasic\<Name>, final,
// extending PasicRecord, with typed properties; PHP creates, changes, and
// passes records.
include __DIR__ . "/record_types_a.inc.bas";

$c = new ReflectionClass('pasic\Account');
echo $c->getName(), $c->isFinal() ? " final" : "", " extends ", $c->getParentClass()->getName(),
    " in ", basename($c->getFileName()), " line ", $c->getStartLine(), "\n";
foreach ($c->getProperties() as $p) {
    echo "  ", $p->getType(), " $", $p->getName(), $p->isReadOnly() ? " readonly" : "",
        $p->hasHooks() ? " hooked" : "", "\n";
}
echo "PasicRecord abstract: ", var_export((new ReflectionClass('PasicRecord'))->isAbstract(), true), "\n";

// The constructor takes fields by name; a nested record from an array
$a = new pasic\Account(owner: "Ann", balance: 10, opened: ['day' => 3, 'month' => 4]);
var_dump($a->owner, $a->balance, $a->opened->day);
$a->owner = "a very long name";       // the hook pads and cuts
var_dump($a->owner);
$a->owner = "Bo";
var_dump($a->owner);

// Errors: unknown fields, types, the readonly nested record
$tries = [
    'positional' => fn() => new pasic\Account("Ann"),
    'unknown field' => fn() => new pasic\Account(nope: 1),
    'write unknown' => function () use ($a) { $a->nope = 1; },
    'unset' => function () use ($a) { unset($a->balance); },
    'type' => function () use ($a) { $a->balance = "lots"; },
    'replace nested' => function () use ($a) { $a->opened = new pasic\DateRec(); },
    'nested type' => fn() => new pasic\Account(opened: 5),
    'extend' => fn() => new class extends PasicRecord {},
];
foreach ($tries as $what => $f) {
    try {
        $f();
        echo "$what: no error\n";
    } catch (Throwable $e) {
        echo "$what: ", get_class($e), ": ", $e->getMessage(), "\n";
    }
}

// clone is deep; copyFrom copies into the existing object
$b = clone $a;
$b->opened->day = 30;
echo $a->opened->day, " ", $b->opened->day, "\n";
$a->copyFrom($b);
echo $a->opened->day, "\n";

// Arrays and the GET/PUT image
print_r($a->toArray());
$c2 = pasic\Account::fromArray(['owner' => 'Cy', 'opened' => ['year' => 1999]]);
echo $c2->owner, "|", $c2->opened->year, "\n";
echo pasic\Account::size(), " ", pasic\DateRec::size(), " ", strlen($a->toBytes()), " ", bin2hex(pasic\DateRec::fromArray(['day' => 1, 'year' => 2])->toBytes()), "\n";
$d = new pasic\Account();
$d->fromBytes($a->toBytes());
echo json_encode($d), "\n";
echo json_encode($d == $a), "\n";

// PASIC procedures with record parameters
pasic\deposit($a, 5);
echo $a->balance, " ", $a->opened->day, " ", pasic\owner($a), "\n";
try {
    pasic\deposit(new pasic\DateRec(), 1);
} catch (PasicError $e) {
    echo get_class($e), " ", $e->getCode(), ": ", $e->getMessage(), "\n";
}

// The same TYPE in another file is the same class; another layout is an error
include __DIR__ . "/record_types_b.inc.bas";
try {
    include __DIR__ . "/record_types_c.inc.bas";
} catch (PasicError $e) {
    echo get_class($e), " ", $e->getCode(), ": ", str_replace(__DIR__ . "/", "", $e->getMessage()), "\n";
}
