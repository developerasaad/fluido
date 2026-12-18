#!/usr/bin/env bash
# Lightweight local validation: syntax-checks every translation unit and the
# public headers with the local compiler. Full compilation happens in CI;
# this only catches obvious breakage before a push.
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
CXX="${CXX:-g++}"
STD=-std=c++23
FLAGS=($STD -Wall -Wextra -I"$ROOT/include" -I"$ROOT/src" -I"$ROOT/tests")

status=0
for f in "$ROOT"/src/*.cpp "$ROOT"/src/*/*.cpp; do
    [[ -e "$f" ]] || continue
    echo "-- $f"
    "$CXX" -fsyntax-only "${FLAGS[@]}" "$f" || status=1
done

echo "-- public headers"
cat > /tmp/fluido_headers.cpp <<'EOF'
#include <fluido/fluido.hpp>
#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/geometry.hpp>
#include <fluido/id.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/theme.hpp>
int main() { return 0; }
EOF
"$CXX" -fsyntax-only "${FLAGS[@]}" /tmp/fluido_headers.cpp || status=1

for f in "$ROOT"/tests/*_tests.cpp "$ROOT"/tests/test_main.cpp; do
    echo "-- $f"
    "$CXX" -fsyntax-only "${FLAGS[@]}" "$f" || status=1
done

exit $status
