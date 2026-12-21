#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Configures and builds Fluido through the project's CMake presets: the
# shared library, the test suite and the applications of the testing
# package from ONE build. The validation pipeline builds exactly once
# per configuration and every later suite, capture and packaging step
# consumes that build; this script never rebuilds another configuration
# implicitly.
#
# Usage: scripts/build.sh [--preset NAME] [targets...]
#   --preset NAME   configure/build preset (ci-release, ci-sanitize);
#                   default ci-release
#   targets...      optional build-target restriction
#
# The shared dependency cache FLUIDO_DEP_CACHE (exported by the scripts
# and CI) moves fetched dependency sources and builds under one
# directory so CI can cache them by pin. This script keeps one cache per
# preset: the sanitizer build instruments the fetched Dawn objects too,
# so its dependency state must never mix with the release build's.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="ci-release"
TARGETS=()
while (($#)); do
    case "$1" in
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        --*) echo "build.sh: unknown argument: $1" >&2; exit 2 ;;
        *) TARGETS+=("$1") ;;
    esac
    shift
done

case "$PRESET" in
    ci-release|ci-sanitize) ;;
    *) echo "build.sh: unknown preset '$PRESET' (ci-release or ci-sanitize)" >&2; exit 2 ;;
esac

# One dependency-cache directory per preset: the cached Dawn objects of
# the release build and the sanitizer build are different, incompatible
# compiled states of the same pin.
export FLUIDO_DEP_CACHE="${FLUIDO_DEP_CACHE:-$HOME/.cache/fluido}"
export FLUIDO_DEP_CACHE="$FLUIDO_DEP_CACHE/$PRESET"
mkdir -p "$FLUIDO_DEP_CACHE"

cd "$ROOT"

cmake --preset "$PRESET"
if ((${#TARGETS[@]})); then
    cmake --build --preset "$PRESET" --target "${TARGETS[@]}"
else
    cmake --build --preset "$PRESET"
fi
