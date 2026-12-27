#!/usr/bin/env bash
# Configure, build, and test PASIC. Runs inside the pasic-dev container
# (see Makefile) or on any host with a C++23 compiler, CMake, and Ninja.
# Ninja is the only supported generator.
#
#   ./build.sh                  build and run tests
#   ./build.sh --update-golden  regenerate tests/**/*.expected (review the diff!)
set -euo pipefail
cd "$(dirname "$0")"

CXX="${CXX:-$(command -v clang++ || command -v c++)}"
command -v ninja >/dev/null 2>&1 || { echo "build.sh: ninja is required (apt install ninja-build)" >&2; exit 1; }
# A build directory configured with another generator cannot switch to Ninja.
if [[ -f build/CMakeCache.txt ]] && ! grep -q '^CMAKE_GENERATOR:INTERNAL=Ninja$' build/CMakeCache.txt; then
    echo "build.sh: build/ was configured with another generator; run 'make clean' first" >&2
    exit 1
fi

cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER="$CXX"
cmake --build build

if [[ "${1:-}" == "--update-golden" ]]; then
    PASIC_UPDATE_GOLDEN=1 ctest --test-dir build --output-on-failure
else
    ctest --test-dir build --output-on-failure
fi
