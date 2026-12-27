<?php
// Loaded by interop.bas with LOAD.
const GREETING = "hello from PHP";
function interop_sum(PasicArray $a): float {
    $sum = 0;
    foreach ($a as $i => $v) $sum += $v;
    return $sum;
}
function interop_fill(PasicArray $a): void {
    for ($i = $a->lbound(); $i <= $a->ubound(); $i++) $a[$i] = $i * $i;
}
function interop_grid(PasicArray $g): string {
    $g->set("changed", 2, 1);
    return json_encode($g->toArray()) . " count=" . count($g) . " dims=" . $g->dimensions();
}
function interop_counter(): object { return new ArrayObject([1, 2, 3]); }
function interop_count(object $o): int { return count($o); }
function interop_append(&$list, $v): void { $list[] = $v; }
function interop_fail(): void { throw new RuntimeException("PHP says no"); }
class InteropShape {
    const SIDES = 4;
    public const LABEL = "square";
}
$interop_global = "global value";
putenv("PASIC_TEST_VAR=envtext");
putenv("PASIC_TEST_NUM=41");
putenv("PASIC_EMPTY=");
