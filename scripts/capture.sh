#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Runs the Phase 5 headless snapshot pipeline: the deterministic capture
# harness (tests/capture) renders the demonstration scenes through the
# real native engine (Dawn / Vulkan, software adapter acceptable), writes
# the PNG gallery and the manifest, and validates every capture.
#
# Usage: scripts/capture.sh [--preset NAME]
#   --preset NAME   the configured build preset that contains the
#                   fluido_capture executable (default ci-release)
#
# The script requires the project to be built (scripts/build.sh) and a
# working Vulkan adapter. GitHub Actions consumes this script; it does not
# duplicate the capture logic.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="ci-release"
while (($#)); do
    case "$1" in
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        *) echo "capture.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

case "$PRESET" in
    ci-release|ci-sanitize) ;;
    *) echo "capture.sh: unknown preset '$PRESET'" >&2; exit 2 ;;
esac

BUILD="$ROOT/build/$PRESET"
HARNESS="$BUILD/tests/fluido_capture"
[[ -x "$HARNESS" ]] || {
    echo "capture.sh: $HARNESS not found; run scripts/build.sh --preset $PRESET" >&2
    exit 1
}

ART="$ROOT/build/test-artifacts/captures"
mkdir -p "$ART"

# The checkout under a GitHub Actions container is owned by a different
# account than the container user, so plain git refuses it as dubious
# ownership; the per-invocation safe.directory answers it without mutating
# any global configuration.
COMMIT=$(git -c safe.directory="$ROOT" -C "$ROOT" rev-parse HEAD \
    2>/dev/null || echo "unknown")
BACKEND=$(vulkaninfo --summary 2>/dev/null \
    | grep -m1 'deviceName' | tr '\t' ' ' | tr -s ' ' \
    | sed 's/^ //')
[[ -n "$BACKEND" ]] || BACKEND="adapter unrecorded (vulkaninfo unavailable)"
GPU=$(vulkaninfo --summary 2>/dev/null \
    | grep -m1 'apiVersion' | tr '\t' ' ' | tr -s ' ' \
    | sed 's/^ //')
DATE=$(date -u +"%Y-%m-%dT%H:%M:%SZ")

echo "== headless snapshot pipeline (preset: $PRESET) =="
echo "== harness: $HARNESS =="
set +e
"$HARNESS" --output "$ART" 2>&1 | tee "$ART/capture-run.log"
RC=${PIPESTATUS[0]}
set -e

if ((RC != 0)); then
    echo "capture.sh: the capture harness reported invalid captures (exit $RC)" >&2
    exit "$RC"
fi

# The manifest: commit, backend, per-capture lines from the harness.
{
    echo "fluido snapshot gallery"
    echo "commit: $COMMIT"
    echo "backend: Vulkan (Dawn Native) via $BACKEND"
    [[ -n "$GPU" ]] && echo "api: $GPU"
    echo "generated: $DATE"
    echo "pipeline: scripts/capture.sh (preset $PRESET)"
    echo
    grep '^CAPTURE|' "$ART/capture-run.log" | tr -d '\r'
} > "$ART/manifest.txt"

COUNT=$(grep -c '^CAPTURE|' "$ART/manifest.txt" || true)
PNGS=$(find "$ART" -maxdepth 1 -name '*.png' | wc -l)
if ((COUNT == 0)) || ((PNGS != COUNT)); then
    echo "capture.sh: manifest entries ($COUNT) and PNG files ($PNGS) disagree" >&2
    exit 1
fi

echo "== $COUNT snapshot(s) written to $ART =="
echo "== snapshot pipeline complete =="
