#!/usr/bin/env bash
# Controlled frame-budget benchmark of the showcase, with the original
# compare semantics (fail when the candidate is more than 15 percent slower
# than the baseline). Hardware GPUs measure frames; software Vulkan runs are
# reported as such and never compared against hardware numbers.
#
# Usage: ./scripts/benchmark.sh [--release] [--baseline <dir>] [--candidate <dir>]
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
BASELINE=""
CANDIDATE=""
while (($#)); do
    case "$1" in
        --release) PRESET="release" ;;
        --baseline) shift; BASELINE="$1" ;;
        --candidate) shift; CANDIDATE="$1" ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

SHOWCASE="$ROOT/build/$PRESET/examples/showcase/showcase"
[[ -f "$SHOWCASE.exe" ]] && SHOWCASE="$SHOWCASE.exe"
if [[ ! -x "$SHOWCASE" ]]; then
    echo "benchmark.sh: showcase binary not found at $SHOWCASE" >&2
    echo "the showcase lands with milestone H; build it with scripts/build.sh --$PRESET" >&2
    exit 1
fi

OUT="$ROOT/bench"
mkdir -p "$OUT"

# Which renderer is in use decides what the numbers mean.
RENDERER=$("$SHOWCASE" --describe 2>/dev/null || echo "unknown")
echo "renderer: $RENDERER"

if [[ -n "$BASELINE" && -n "$CANDIDATE" ]]; then
    "$SHOWCASE" --compare "$BASELINE" "$CANDIDATE"
else
    "$SHOWCASE" --bench "$OUT/frame.txt"
    echo "wrote $OUT/frame.txt"
fi
