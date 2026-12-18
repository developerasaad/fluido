#!/usr/bin/env bash
# Renders the showcase headlessly and compares the captures with the pinned
# Rust reference. Normal Fluido-only builds need no reference checkout.
#
# Usage: ./scripts/capture.sh [--release|--debug] [--compare] [--reference DIR]
#   --compare      also diff the captures against the reference baseline
#   --reference DIR  the reference capture directory; default
#                   captures-reference, produced by a run of the showcase of
#                   the pinned rust-glass revision (reference.yml does it)
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
COMPARE=0
REFERENCE=""
while (($#)); do
    case "$1" in
        --release) PRESET="release" ;;
        --debug) PRESET="debug" ;;
        --compare) COMPARE=1 ;;
        --reference) shift; REFERENCE="${1:-}" ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done
[[ -n "$REFERENCE" ]] || REFERENCE="$ROOT/captures-reference"

OUT="$ROOT/captures"
SHOWCASE="$ROOT/build/$PRESET/examples/showcase/showcase"
[[ -f "$SHOWCASE.exe" ]] && SHOWCASE="$SHOWCASE.exe"

if [[ ! -x "$SHOWCASE" ]]; then
    echo "capture.sh: showcase binary not found at $SHOWCASE" >&2
    echo "build it with scripts/build.sh --$PRESET" >&2
    exit 1
fi

mkdir -p "$OUT"
"$SHOWCASE" --capture "$OUT"
echo "captures written to $OUT"

if [[ "$COMPARE" == 1 ]]; then
    if [[ ! -d "$REFERENCE" ]]; then
        echo "capture.sh: reference captures not found at $REFERENCE" >&2
        echo "run the showcase of the pinned rust-glass revision with --capture" >&2
        echo "(the Reference baseline workflow produces them)" >&2
        exit 1
    fi
    if [[ ! -f "$REFERENCE/report.txt" ]]; then
        echo "capture.sh: $REFERENCE does not look like a reference capture directory" >&2
        exit 1
    fi
    COMPARE_BIN="$ROOT/build/$PRESET/tests/capture_compare"
    [[ -f "$COMPARE_BIN.exe" ]] && COMPARE_BIN="$COMPARE_BIN.exe"
    if [[ ! -x "$COMPARE_BIN" ]]; then
        echo "capture.sh: capture_compare not found at $COMPARE_BIN" >&2
        echo "build it with scripts/build.sh --$PRESET" >&2
        exit 1
    fi
    DIFF_OUT="$ROOT/captures-diff"
    mkdir -p "$DIFF_OUT"
    set +e
    "$COMPARE_BIN" "$REFERENCE" "$OUT" "$DIFF_OUT"
    STATUS=$?
    set -e
    if [[ "$STATUS" == 0 ]]; then
        echo "capture.sh: every pixel of every capture matches the reference"
    elif [[ "$STATUS" == 1 ]]; then
        echo "capture.sh: captures differ from the reference; see $DIFF_OUT/report.txt" >&2
        exit "$STATUS"
    else
        echo "capture.sh: could not compare the captures" >&2
        exit "$STATUS"
    fi
fi
