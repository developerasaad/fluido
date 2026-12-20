#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Runs the Fluido validation suites.
#
# Usage: scripts/test.sh --suite foundation|native|wayland [--preset NAME]
#           [--skip-consumer]
#   foundation  library test suite on the configured build: the ctest
#               suite of every implemented domain (foundation through
#               runtime, including the GPU fixtures), the static
#               include/domain check with its negative fixture, and the
#               installed-consumer check via scripts/package.sh
#               --foundation (unless --skip-consumer, used for the
#               sanitizer build).
#   native      Phase 0 probe suite: dawn_vulkan_probe,
#               same_device_embed, text_stack_probe and dmabuf_interop
#               (exit 3 of dmabuf_interop records the hardware-only
#               interop gate BLOCKED, not a failure).
#   wayland     Phase 0 headless compositor harness: labwc under the
#               wlroots headless backend, the wayland_present probe and
#               programmatic verification of the composited captures.
#
# The suite must match the built project: foundation builds with the
# library presets (ci-release, ci-sanitize); native/wayland with the probe
# presets (ci-release, ci-lean). Build first with scripts/build.sh.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
SUITE=""
PRESET="ci-release"
SKIP_CONSUMER=0
have() { command -v "$1" >/dev/null 2>&1; }
while (($#)); do
    case "$1" in
        --suite) shift; SUITE="${1:?--suite requires a value}" ;;
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        --skip-consumer) SKIP_CONSUMER=1 ;;
        *) echo "test.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

case "$SUITE" in
    foundation|native|wayland) ;;
    *) echo "test.sh: --suite foundation, native or wayland is required" >&2; exit 2 ;;
esac

case "$SUITE:$PRESET" in
    foundation:ci-release|foundation:ci-sanitize) ;;
    native:ci-release) ;;
    wayland:ci-lean) ;;
    *) echo "test.sh: preset '$PRESET' does not match suite '$SUITE'" >&2; exit 2 ;;
esac

# --- foundation suite ---------------------------------------------------------
if [[ "$SUITE" == "foundation" ]]; then
    BUILD="$ROOT/build/$PRESET"
    [[ -f "$BUILD/build.ninja" ]] || {
        echo "test.sh: $BUILD is not configured; run scripts/build.sh --preset $PRESET" >&2
        exit 1
    }
    if [[ "$PRESET" == "ci-sanitize" ]]; then
        # Third-party process-lifetime state of the sanitizer run (the
        # documented ASan-runtime-internal allocations; see the header of
        # sanitizer_third_party.supp). Every application leak stays fully
        # reported.
        export LSAN_OPTIONS="suppressions=$SCRIPT_DIR/sanitizer_third_party.supp"
    fi
    echo "== library tests (foundation through runtime; preset: $PRESET) =="
    ctest --test-dir "$BUILD" --output-on-failure

    echo "== static include/domain check =="
    python3 "$SCRIPT_DIR/check_dependencies.py" --root "$ROOT"
    echo "== checker self-test (negative fixture) =="
    python3 "$SCRIPT_DIR/check_dependencies.py" --self-test

    if [[ "$SKIP_CONSUMER" == 0 ]]; then
        echo "== installed foundation consumer =="
        "$SCRIPT_DIR/package.sh" --foundation --preset "$PRESET"
    fi
    echo "== foundation suite complete =="
    exit 0
fi

# --- native / wayland probe suites (Phase 0 fixtures) -------------------------
BIN="$ROOT/probes/build/$PRESET"
ART="$ROOT/build/test-artifacts/$SUITE"
mkdir -p "$ART"

run_probe() {
    local name="$1"
    shift
    local log="$ART/$name.log"
    echo "== $name =="
    set +e
    "$BIN/$name" "$@" 2>&1 | tee "$log"
    local rc=${PIPESTATUS[0]}
    set -e
    echo "== $name exit: $rc"
    return "$rc"
}

if [[ "$SUITE" == "native" ]]; then
    for name in dawn_vulkan_probe same_device_embed text_stack_probe; do
        [[ -x "$BIN/$name" ]] || { echo "test.sh: $BIN/$name not found" >&2; exit 1; }
        run_probe "$name"
    done

    # Hardware-only gate: exit 3 records the interop capability absent in
    # this environment (software Vulkan), with the fixture provided for
    # the owner to run on capable hardware. Exit 0 proves the interop
    # where the environment supports it; anything else is a failure.
    [[ -x "$BIN/dmabuf_interop" ]] || { echo "test.sh: $BIN/dmabuf_interop not found" >&2; exit 1; }
    if run_probe "dmabuf_interop"; then
        echo "GATE  dmabuf interop: proven in this environment"
    else
        rc=$?
        if [[ "$rc" == 3 ]]; then
            echo "GATE  dmabuf interop: BLOCKED (capability absent in this environment; hardware-only gate recorded)"
        else
            echo "GATE  dmabuf interop: FAILED unexpectedly (exit $rc)" >&2
            exit 1
        fi
    fi
    echo "== native suite complete =="
    exit 0
fi

# --- wayland suite ------------------------------------------------------------
[[ -x "$BIN/wayland_present" ]] || { echo "test.sh: $BIN/wayland_present not found" >&2; exit 1; }
have labwc grim || { echo "test.sh: labwc and grim are required" >&2; exit 1; }

RUNTIME=$(mktemp -d)
CAPTURE_DIR="$ART"
chmod 700 "$RUNTIME"

cat > "$RUNTIME/rc.xml" << 'XML'
<?xml version="1.0"?>
<labwc_config>
  <core>
    <decoration>client</decoration>
  </core>
</labwc_config>
XML

cleanup() {
    [[ -n "${LABWC_PID:-}" ]] && kill "$LABWC_PID" 2>/dev/null || true
    rm -rf "$RUNTIME"
}
trap cleanup EXIT

echo "== starting labwc (headless) =="
XDG_RUNTIME_DIR="$RUNTIME" \
WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 \
labwc -c "$RUNTIME/rc.xml" >"$ART/labwc.log" 2>&1 &
LABWC_PID=$!

# labwc picks its own socket name; wait for any socket to appear in the
# runtime dir and use that name for the probe and grim.
SOCK=""
for _ in $(seq 1 150); do
    SOCK=$(find "$RUNTIME" -maxdepth 1 -type s -printf '%f\n' 2>/dev/null | head -1)
    [[ -n "$SOCK" ]] && break
    # Stop early if the compositor died.
    kill -0 "$LABWC_PID" 2>/dev/null || break
    sleep 0.2
done
if [[ -z "$SOCK" ]]; then
    echo "test.sh: no compositor socket appeared" >&2
    cat "$ART/labwc.log" >&2 || true
    exit 1
fi
echo "compositor socket: $SOCK"
export XDG_RUNTIME_DIR="$RUNTIME"
export WAYLAND_DISPLAY="$SOCK"

echo "== running wayland_present (Wayland protocol debug on) =="
XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$SOCK" WAYLAND_DEBUG=1 \
    run_probe wayland_present "$CAPTURE_DIR"

echo "== verifying captures =="
python3 "$SCRIPT_DIR/verify_captures.py" "$CAPTURE_DIR/capture-1.png" "$CAPTURE_DIR/capture-2.png" "$CAPTURE_DIR/capture-3.png" | tee "$ART/verify_captures.log"

echo "== wayland suite complete =="
