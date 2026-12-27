<?php
// Loaded by foreach_php.bas and objects.bas.
namespace Shop;

class Cart implements \IteratorAggregate {
    private array $items = [];
    public static int $created = 0;

    public function __construct(public string $currency = "EUR") { self::$created++; }

    public function add(string $name, int $count, float $price): static {
        $this->items[$name] = ['count' => $count, 'price' => $price];
        return $this;
    }

    public function total(): float {
        return array_sum(array_map(fn($i) => $i['count'] * $i['price'], $this->items));
    }

    public function getIterator(): \Iterator { return new \ArrayIterator($this->items); }

    public function fill(&$out): void { $out = array_keys($this->items); }

    public static function created(): int { return self::$created; }

    public function __call(string $name, array $args): string { return "magic $name(" . implode(",", $args) . ")"; }

    private function secret(): void {}

    public function __destruct() { echo "[cart destroyed]\n"; }
}

abstract class Shape {}

class Strict {
    public function __construct(int $n) {
        if ($n < 0) throw new \InvalidArgumentException("negative: $n");
    }
}

function countdown(int $n): \Generator {
    while ($n > 0) yield "k$n" => $n--;
}

function failing(): \Generator {
    yield 1;
    throw new \RuntimeException("generator failed");
}

function sum_array(\PasicArray $a): float { return array_sum($a->toArray()); }
