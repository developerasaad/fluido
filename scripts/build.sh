#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Configures and builds the Fluido library (root CMake project) or the
# Phase 0 feasibility probes through their CMake presets.
#
# Usage: scripts/build.sh [--project library|probes] [--preset NAME] [targets...]
#   --project library (default)  the Fluido library and its tests
#   --project probes             the Phase 0 feasibility probe project
#   --preset NAME               configure preset of the selected project;
#                               library presets: ci-release, ci-sanitize;
#                               probe presets: ci-release, ci-lean
#   targets...                  optional build-target restriction
#
# The shared dependency cache FLUIDO_DEP_CACHE (exported by the scripts
# and CI) moves fetched dependency sources and builds under one directory
# so CI can cache them by pin. Since Phase 2 the library build fetches the
# pinned Dawn build too (the graphics domain links it), so both the library
# and the probe project share the same cache and one Dawn configuration.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PROJECT="library"
PRESET="ci-release"
TARGETS=()
while (($#)); do
    case "$1" in
        --project) shift; PROJECT="${1:?--project requires a value}" ;;
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        --*) echo "build.sh: unknown argument: $1" >&2; exit 2 ;;
        *) TARGETS+=("$1") ;;
    esac
    shift
done

case "$PROJECT" in
    library|probes) ;;
    *) echo "build.sh: unknown project: $PROJECT (library or probes)" >&2; exit 2 ;;
esac

case "$PROJECT:$PRESET" in
    library:ci-release|library:ci-sanitize) ;;
    probes:ci-release|probes:ci-lean) ;;
    *) echo "build.sh: unknown preset '$PRESET' for project '$PROJECT'" >&2; exit 2 ;;
esac

# The dependency cache serves the library build (Dawn of the graphics
# domain) exactly as it serves the probe build.
export FLUIDO_DEP_CACHE="${FLUIDO_DEP_CACHE:-$HOME/.cache/fluido}"
mkdir -p "$FLUIDO_DEP_CACHE"

if [[ "$PROJECT" == "probes" ]]; then
    cd "$ROOT/probes"
else
    cd "$ROOT"
fi

cmake --preset "$PRESET"
if ((${#TARGETS[@]})); then
    cmake --build --preset "$PRESET" --target "${TARGETS[@]}"
else
    cmake --build --preset "$PRESET"
fi
