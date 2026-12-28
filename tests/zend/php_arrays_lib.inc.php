<?php
// Loaded by php_arrays.bas.

// Returns its argument: a PasicArray as an @ value.
function same(mixed $x): mixed { return $x; }

// An ArrayAccess object that logs its calls.
class Bag implements ArrayAccess {
    private array $items = [];
    public function offsetExists(mixed $k): bool { echo "exists($k) "; return isset($this->items[$k]); }
    public function offsetGet(mixed $k): mixed { echo "get($k) "; return $this->items[$k] ?? null; }
    public function offsetSet(mixed $k, mixed $v): void {
        echo "set(" . ($k ?? "null") . ") ";
        if ($k === null) $this->items[] = $v; else $this->items[$k] = $v;
    }
    public function offsetUnset(mixed $k): void { echo "unset($k) "; unset($this->items[$k]); }
}
