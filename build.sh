#!/usr/bin/env bash
# Configure, build, and test PASIC. Runs inside the pasic-dev container
# (see Makefile) or on any host with a C++23 compiler, CMake, and Ninja.
#
#   ./build.sh                  build and run tests
#   ./build.sh --update-golden  regenerate tests/**/*.expected (review the diff!)
set -euo pipefail
cd "$(dirname "$0")"

GENERATOR="Unix Makefiles"
command -v ninja >/dev/null 2>&1 && GENERATOR="Ninja"
CXX="${CXX:-$(command -v clang++ || command -v c++)}"

cmake -S . -B build -G "$GENERATOR" -DCMAKE_CXX_COMPILER="$CXX"
cmake --build build

if [[ "${1:-}" == "--update-golden" ]]; then
    PASIC_UPDATE_GOLDEN=1 ctest --test-dir build --output-on-failure
else
    ctest --test-dir build --output-on-failure
fi
