#!/usr/bin/env bash
# Configures and builds Fluido through the CMake presets.
#
# Usage: ./scripts/build.sh [--release|--debug|--foundation] [targets...]
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
TARGETS=()
for arg in "$@"; do
    case "$arg" in
        --release) PRESET="release" ;;
        --debug) PRESET="debug" ;;
        --foundation) PRESET="foundation" ;;
        --*) echo "unknown argument: $arg" >&2; exit 2 ;;
        *) TARGETS+=("$arg") ;;
    esac
done

# Shared dependency cache, also primed by dependencies.sh.
export FLUIDO_DEP_CACHE="${FLUIDO_DEP_CACHE:-$HOME/.cache/fluido}"
export FETCHCONTENT_BASE_DIR="$FLUIDO_DEP_CACHE/fetch"
mkdir -p "$FLUIDO_DEP_CACHE"

# MSYS/Git Bash: pass the environment through to native tools.
if [[ -n "${MSYSTEM:-}" ]]; then
    export CMAKE_GENERATOR="Ninja"
fi

cmake --preset "$PRESET" -S "$ROOT"
if ((${#TARGETS[@]})); then
    cmake --build --preset "$PRESET" --target "${TARGETS[@]}"
else
    cmake --build --preset "$PRESET"
fi
