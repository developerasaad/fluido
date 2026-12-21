#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# The snapshot gallery pipeline (the Phase 5 headless gallery extended by
# the Phase 6 scenarios). One gallery directory holds every capture and
# one manifest describes them with their categories:
#   offscreen/   the deterministic headless scenes through the real
#                native renderer (fluido_capture, including the
#                premultiplied-alpha transparency scene);
#   native/      the compositor-integrated grim captures of the
#                wayland-native suite (the demonstration smoke run, the
#                popup-open placement, the 1.5/2 output scales, the
#                translucency pair, the full output) - the suite must
#                have run first;
#   embedding/   the trusted same-device composited render exported by
#                the embedding fixture (the verified-bytes render over
#                a granted backdrop).
# This script consumes the existing build; it never initiates another
# framework build.
#
# Usage: scripts/capture.sh [--preset NAME]
#   --preset NAME   the configured build preset (default ci-release)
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
EMBEDDING="$BUILD/tests/embedding_tests"
[[ -x "$HARNESS" ]] || {
    echo "capture.sh: $HARNESS not found; run scripts/build.sh --preset $PRESET" >&2
    exit 1
}

GALLERY="$ROOT/build/test-artifacts/gallery"
OFFSCREEN="$GALLERY/offscreen"
EMBEDDING_DIR="$GALLERY/embedding"
NATIVE_DIR="$GALLERY/native"
mkdir -p "$OFFSCREEN" "$EMBEDDING_DIR"

# The checkout under a GitHub Actions container is owned by a different
# account than the container user, so plain git refuses it as dubious
# ownership; the per-invocation safe.directory answers it without
# mutating any global configuration.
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

echo "== snapshot gallery pipeline (preset: $PRESET) =="

# --- The offscreen scenes -----------------------------------------------------
echo "== harness: $HARNESS =="
set +e
"$HARNESS" --output "$OFFSCREEN" 2>&1 | tee "$OFFSCREEN/capture-run.log"
RC=${PIPESTATUS[0]}
set -e

if ((RC != 0)); then
    echo "capture.sh: the capture harness reported invalid captures (exit $RC)" >&2
    exit "$RC"
fi

# --- The trusted-backdrop composited render -------------------------------------
# The embedding fixture's verified render exported as the gallery entry;
# the ordinary ctest run writes nothing, the export is explicit here.
echo "== embedding fixture export =="
FLUIDO_EMBEDDING_CAPTURE="$EMBEDDING_DIR/embedding-trusted-backdrop.png" \
    "$EMBEDDING" > "$EMBEDDING_DIR/embedding-run.log" 2>&1 || {
        cat "$EMBEDDING_DIR/embedding-run.log" >&2
        exit 1
    }

# --- The manifest -----------------------------------------------------------------
# Every category in one manifest: the offscreen entries (from the
# harness), the native compositor-integrated captures (written by the
# wayland-native suite when it ran) and the embedding entry.
{
    echo "fluido snapshot gallery"
    echo "commit: $COMMIT"
    echo "backend: Vulkan (Dawn Native) via $BACKEND"
    [[ -n "$GPU" ]] && echo "api: $GPU"
    echo "generated: $DATE"
    echo "pipeline: scripts/capture.sh (preset $PRESET)"
    echo
    echo "offscreen captures (deterministic headless scenes):"
    grep '^CAPTURE|' "$OFFSCREEN/capture-run.log" | tr -d '\r' \
        | sed 's/^CAPTURE|/OFFSCREEN|/'
    echo
    echo "native captures (compositor-integrated grim output of the"
    echo "wayland-native suite):"
    for png in "$NATIVE_DIR"/*.png; do
        [[ -f "$png" ]] || continue
        echo "NATIVE|$(basename "$png")|$(basename "$png" .png | tr - _)"
    done
    echo
    echo "embedding capture (trusted same-device composited render):"
    echo "EMBEDDING|embedding-trusted-backdrop.png|verified composited render over a granted backdrop"
} > "$GALLERY/manifest.txt"

OFFSCREEN_COUNT=$(grep -c '^OFFSCREEN|' "$GALLERY/manifest.txt" || true)
NATIVE_COUNT=$(grep -c '^NATIVE|' "$GALLERY/manifest.txt" || true)
PNGS=$(find "$OFFSCREEN" -maxdepth 1 -name '*.png' | wc -l)
if ((PNGS != OFFSCREEN_COUNT)); then
    echo "capture.sh: manifest entries ($OFFSCREEN_COUNT) and PNG files ($PNGS) disagree" >&2
    exit 1
fi
if [[ ! -f "$EMBEDDING_DIR/embedding-trusted-backdrop.png" ]]; then
    echo "capture.sh: the embedding composited capture is missing" >&2
    exit 1
fi

echo "== $OFFSCREEN_COUNT offscreen, $NATIVE_COUNT native, 1 embedding capture(s) =="
echo "== snapshot gallery complete: $GALLERY =="
