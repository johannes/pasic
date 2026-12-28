<?php
function pasic_test_bump(pasic\Pt $p): void { $p->x += 41; }
// The elements are the records; assigning one copies the fields into it.
function pasic_test_second_x(PasicArray $a): int {
    $a[2]->x *= 6;
    $a[1] = new pasic\Pt(x: 9, tag: "copy");
    try {
        $a[1] = new ArrayObject();
    } catch (TypeError $e) {
        echo get_class($e), ": ", $e->getMessage(), "\n";
    }
    return $a[2]->x;
}
