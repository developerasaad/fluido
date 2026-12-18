#!/usr/bin/env bash
# Controlled frame-budget benchmark of the showcase, with the original
# compare semantics (fail when the candidate is more than 15 percent slower
# than the baseline). Hardware GPUs measure frames; software Vulkan runs are
# reported as such and never compared against hardware numbers.
#
# Usage:
#   ./scripts/benchmark.sh [--release]                    bench this build
#   ./scripts/benchmark.sh [--release] --against SHA      bench the commit
#                                                         SHA first, then
#                                                         this build, and
#                                                         compare the two
# The values of a run are written to bench/base.txt (SHA) and bench/head.txt
# (this build); a run of several files keeps its best values, as upstream.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
AGAINST=""
while (($#)); do
    case "$1" in
        --release) PRESET="release" ;;
        --against) shift; AGAINST="$1" ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

SHOWCASE="$ROOT/build/$PRESET/examples/showcase/showcase"
[[ -f "$SHOWCASE.exe" ]] && SHOWCASE="$SHOWCASE.exe"
if [[ ! -x "$SHOWCASE" ]]; then
    echo "benchmark.sh: showcase binary not found at $SHOWCASE" >&2
    echo "build it with scripts/build.sh --$PRESET" >&2
    exit 1
fi

OUT="$ROOT/bench"
mkdir -p "$OUT"

# Which renderer is in use decides what the numbers mean.
RENDERER=$("$SHOWCASE" --describe 2>/dev/null || echo "unknown")
echo "renderer: $RENDERER"

run_bench() {
    local showcase="$1" target="$2"
    "$showcase" --bench "$target"
}

if [[ -n "$AGAINST" ]]; then
    # The baseline: the same machine builds the other revision from a
    # worktree and benches it, then this build is benched and the two are
    # compared with the original 15 percent rule.
    if ! git -C "$ROOT" cat-file -e "$AGAINST^{commit}" 2>/dev/null; then
        git -C "$ROOT" fetch origin "$AGAINST" --depth=1
    fi
    WORKTREE=$(mktemp -d)
    trap 'git -C "$ROOT" worktree remove --force "$WORKTREE" 2>/dev/null || rm -rf "$WORKTREE"' EXIT
    git -C "$ROOT" worktree add "$WORKTREE" "$AGAINST" --detach 1>&2
    "$WORKTREE/scripts/dependencies.sh"
    (cd "$WORKTREE" && ./scripts/build.sh --"$PRESET")
    BASE_SHOWCASE="$WORKTREE/build/$PRESET/examples/showcase/showcase"
    [[ -f "$BASE_SHOWCASE.exe" ]] && BASE_SHOWCASE="$BASE_SHOWCASE.exe"
    if [[ ! -x "$BASE_SHOWCASE" ]]; then
        echo "benchmark.sh: baseline build produced no showcase" >&2
        exit 1
    fi
    echo "baseline: $AGAINST"
    BASE_RENDERER=$("$BASE_SHOWCASE" --describe 2>/dev/null || echo "unknown")
    echo "baseline renderer: $BASE_RENDERER"
    if [[ "$BASE_RENDERER" != "$RENDERER" ]]; then
        echo "benchmark.sh: the baseline and this build do not use the same renderer" >&2
        echo "  baseline: $BASE_RENDERER" >&2
        echo "  this:     $RENDERER" >&2
        exit 1
    fi
    run_bench "$BASE_SHOWCASE" "$OUT/base.txt"
    run_bench "$SHOWCASE" "$OUT/head.txt"
    "$SHOWCASE" --compare "$OUT/base.txt" "$OUT/head.txt"
else
    run_bench "$SHOWCASE" "$OUT/frame.txt"
    echo "wrote $OUT/frame.txt"
fi
