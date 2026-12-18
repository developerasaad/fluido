#!/usr/bin/env bash
# Renders the showcase headlessly and compares captures with the pinned Rust
# reference. Normal Fluido-only builds need no reference checkout.
#
# Usage: ./scripts/capture.sh [--release|--debug] [--compare]
#   --compare   also build the reference at the pinned revision and diff
#               the captures; requires a Rust toolchain and reference/
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
COMPARE=0
for arg in "$@"; do
    case "$arg" in
        --release) PRESET="release" ;;
        --debug) PRESET="debug" ;;
        --compare) COMPARE=1 ;;
        *) echo "unknown argument: $arg" >&2; exit 2 ;;
    esac
done

OUT="$ROOT/captures"
SHOWCASE="$ROOT/build/$PRESET/examples/showcase/showcase"
[[ -f "$SHOWCASE.exe" ]] && SHOWCASE="$SHOWCASE.exe"

if [[ ! -x "$SHOWCASE" ]]; then
    echo "capture.sh: showcase binary not found at $SHOWCASE" >&2
    echo "the showcase lands with milestone H; build it with scripts/build.sh --$PRESET" >&2
    exit 1
fi

mkdir -p "$OUT"
"$SHOWCASE" --capture "$OUT"
echo "captures written to $OUT"

if [[ "$COMPARE" == 1 ]]; then
    if [[ ! -d "$ROOT/reference/.git" ]]; then
        echo "capture.sh: reference checkout missing; clone with:" >&2
        echo "  git clone https://github.com/MasterKPG/rust-glass.git reference" >&2
        exit 1
    fi
    REF_SHA=$(git -C "$ROOT/reference" rev-parse HEAD)
    WANT=92ca11a5902f4804cac4dda4d287b0f44c18914d
    if [[ "$REF_SHA" != "$WANT" ]]; then
        echo "capture.sh: reference is at $REF_SHA, expected $WANT" >&2
        exit 1
    fi
    REF_OUT="$ROOT/captures-reference"
    mkdir -p "$REF_OUT"
    (cd "$ROOT/reference/examples/showcase" && cargo run --release --locked -- --capture "$REF_OUT")
    "$SHOWCASE" --compare "$REF_OUT,$OUT"
fi
