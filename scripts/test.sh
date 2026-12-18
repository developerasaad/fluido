#!/usr/bin/env bash
# Runs the Fluido test suite against the selected build. Fails when the test
# binary is missing instead of reporting success.
#
# Usage: ./scripts/test.sh [--release|--debug|--foundation] [--filter PATTERN]
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
FILTER=""
while (($#)); do
    case "$1" in
        --release) PRESET="release" ;;
        --debug) PRESET="debug" ;;
        --foundation) PRESET="foundation" ;;
        --filter) shift; FILTER="${1:-}" ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

BIN="$ROOT/build/$PRESET/tests/fluido_tests"
if [[ ! -x "$BIN" && ! -f "$BIN.exe" ]]; then
    if [[ -f "$BIN.exe" ]]; then BIN="$BIN.exe"; else
        echo "test.sh: $BIN not found; build it first with scripts/build.sh --$PRESET" >&2
        exit 1
    fi
fi
[[ -f "$BIN.exe" ]] && BIN="$BIN.exe"

ctest --preset "$PRESET" --output-on-failure
