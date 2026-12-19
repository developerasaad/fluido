#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Stages the foundation library into a clean install prefix and verifies
# an independent consumer builds, links and runs against it.
#
# Usage: scripts/package.sh --foundation [--preset ci-release] [--stage DIR]
#   --foundation   foundation-scope install check (IMPLEMENTATION.txt 7.3:
#                  a foundation subgate, not full package acceptance)
#   --preset       library build preset (ci-release, ci-sanitize);
#                  default ci-release
#   --stage DIR    keep the staged install in DIR instead of a temp prefix
#
# The full toolkit package (archive, checksums, runtime closure and
# complete install verification) is the Phase 8 gate; this script grows
# with the phases and never reports more than it actually verified.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="ci-release"
STAGE=""
MODE=""
while (($#)); do
    case "$1" in
        --foundation) MODE="foundation" ;;
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        --stage) shift; STAGE="${1:?--stage requires a value}" ;;
        *) echo "package.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

[[ "$MODE" == "foundation" ]] || {
    echo "package.sh: --foundation is the only implemented mode" >&2
    echo "package.sh: full package closure arrives with Phase 8" >&2
    exit 2
}
case "$PRESET" in
    ci-release|ci-sanitize) ;;
    *) echo "package.sh: unknown preset: $PRESET" >&2; exit 2 ;;
esac

BUILD="$ROOT/build/$PRESET"
mkdir -p "$BUILD"

# A package is built from a real build tree; build it if it is missing.
if [[ ! -f "$BUILD/build.ninja" ]]; then
    "$SCRIPT_DIR/build.sh" --preset "$PRESET"
fi

TMP=""
cleanup() { [[ -n "$TMP" ]] && rm -rf "$TMP"; }
trap cleanup EXIT
if [[ -n "$STAGE" ]]; then
    PREFIX="$STAGE"
    mkdir -p "$PREFIX"
else
    TMP=$(mktemp -d)
    PREFIX="$TMP"
fi
PREFIX="$PREFIX/usr"

cmake --install "$BUILD" --prefix "$PREFIX"

# --- Verify the staged install layout ---------------------------------------
MAJOR=0
LIB="$PREFIX/lib/libfluido.so.$MAJOR.1.0"
[[ -f "$LIB" ]] || { echo "package.sh: $LIB missing from the install" >&2; exit 1; }
for link in libfluido.so libfluido.so.$MAJOR; do
    [[ -e "$PREFIX/lib/$link" ]] || { echo "package.sh: symlink $link missing" >&2; exit 1; }
done
for header in fluido.hpp version.hpp foundation/geometry.hpp \
               foundation/transform.hpp foundation/color.hpp \
               foundation/time.hpp foundation/identity.hpp \
               foundation/error.hpp graphics/path.hpp graphics/shape.hpp \
               graphics/image.hpp graphics/material.hpp \
               graphics/painter.hpp graphics/render_frame.hpp \
               graphics/renderer.hpp; do
    [[ -f "$PREFIX/include/fluido/$header" ]] || {
        echo "package.sh: public header $header missing from the install" >&2; exit 1; }
done
[[ -f "$PREFIX/lib/cmake/Fluido/fluido-config.cmake" ]] || {
    echo "package.sh: package config missing" >&2; exit 1; }
echo "staged install verified (libfluido.so.$MAJOR.1.0, headers, cmake config)"

# --- Independent consumer build against the staged prefix --------------------
# Only the prefix is visible: no build tree, no source checkout includes.
WORK=$(mktemp -d)
CONSUMER_SRC="$ROOT/tests/consumer"
cmake -S "$CONSUMER_SRC" -B "$WORK" -GNinja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$PREFIX" >"$WORK/configure.log" 2>&1 || {
    echo "package.sh: consumer configure failed; log follows" >&2
    cat "$WORK/configure.log" >&2
    exit 1
}
cmake --build "$WORK" >"$WORK/build.log" 2>&1 || {
    echo "package.sh: consumer build failed; log follows" >&2
    cat "$WORK/build.log" >&2
    exit 1
}
"$WORK/consumer" || { echo "package.sh: consumer run failed" >&2; exit 1; }
echo "installed foundation consumer built, linked and ran (staged at: $PREFIX)"
rm -rf "$WORK"
