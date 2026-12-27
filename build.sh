#!/usr/bin/env bash
set -e

echo "=== PASIC: CMake/Ninja build helper ==="
mkdir -p build

if command -v ninja >/dev/null 2>&1; then
    GENERATOR="Ninja"
    echo "(Using Ninja)"
else
    GENERATOR="Unix Makefiles"
    echo "(Using Make)"
fi

cmake -B build -G "$GENERATOR" -DCMAKE_CXX_COMPILER=clang++
cmake --build build

echo "=== Build Done ==="