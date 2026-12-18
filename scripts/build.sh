#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE for details.

# Configures and builds the Phase 0 probes through the CMake presets
# of probes/. The shared dependency cache FLUIDO_DEP_CACHE moves the
# fetched Dawn source and its build under one directory so CI can cache
# it by pin.
#
# Usage: scripts/build.sh [--preset NAME] [targets...]
#   --preset NAME   configure preset (ci-release, ci-lean); default ci-release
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
    ci-release|ci-lean) ;;
    *) echo "build.sh: unknown preset: $PRESET" >&2; exit 2 ;;
esac

export FLUIDO_DEP_CACHE="${FLUIDO_DEP_CACHE:-$HOME/.cache/fluido}"
mkdir -p "$FLUIDO_DEP_CACHE"

if [[ ! -f "$ROOT/probes/CMakePresets.json" ]]; then
    echo "build.sh: probes/CMakePresets.json not found" >&2
    exit 1
fi

# The presets live in probes/; cmake resolves --preset files from the
# current directory, so configure and build both run from there.
cd "$ROOT/probes"
cmake --preset "$PRESET"
if ((${#TARGETS[@]})); then
    cmake --build --preset "$PRESET" --target "${TARGETS[@]}"
else
    cmake --build --preset "$PRESET"
fi
