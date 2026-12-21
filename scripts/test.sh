#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Runs the Fluido validation suites.
#
# Usage: scripts/test.sh --suite foundation|native|wayland|
#                          wayland-native|atspi [--preset NAME]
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
#   wayland-native
#               Phase 6 native application suite: the same labwc
#               harness, the actual Application of the library build
#               (window lifecycle, multi-window with a translucent
#               surface, the popup role, the layer-shell panel, the
#               seat through the compositor's own virtual-keyboard and
#               virtual-pointer peers including the repeat policy, a
#               real drag-and-drop from a distinct foreign client, the
#               IME through the compositor's input-method peer, real
#               output scale changes at 1.5 and 2 through
#               wlr-output-management, the idle frame-schedule
#               discipline, an external clipboard exchange with the
#               system's wl-copy/wl-paste clients, the display
#               disconnection teardown) and grim captures of the
#               presented output as the artifacts (the translucent
#               window's composited region is verified between the
#               hidden/shown capture pair).
#   atspi       Phase 6 accessibility suite: a native Fluido application
#               serving its committed semantics under the labwc harness
#               and an isolated D-Bus session with the real at-spi2
#               registry, and an independent python GDBus client
#               enumerating the served tree, verifying the protocol
#               signatures, invoking actions and observing live events.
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
    foundation|native|wayland|wayland-native|atspi) ;;
    *) echo "test.sh: --suite foundation, native, wayland, wayland-native or atspi is required" >&2; exit 2 ;;
esac

case "$SUITE:$PRESET" in
    foundation:ci-release|foundation:ci-sanitize) ;;
    native:ci-release) ;;
    wayland:ci-lean) ;;
    wayland-native:ci-release) ;;
    atspi:ci-release) ;;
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
if [[ "$SUITE" == "wayland" ]]; then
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
    exit 0
fi


# --- wayland-native suite (Phase 6) --------------------------------------------
if [[ "$SUITE" == "wayland-native" ]]; then
    BIN="$ROOT/build/$PRESET/tests"
    [[ -x "$BIN/native_wayland_tests" ]] || { echo "test.sh: $BIN/native_wayland_tests not found (build first)" >&2; exit 1; }
    have labwc || { echo "test.sh: labwc is required" >&2; exit 1; }
    have wl-copy wl-paste || { echo "test.sh: wl-clipboard is required" >&2; exit 1; }
    have grim || { echo "test.sh: grim is required" >&2; exit 1; }

    RUNTIME=$(mktemp -d)
    ART="$ROOT/build/test-artifacts/wayland-native"
    mkdir -p "$ART"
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

    echo "== starting labwc (headless) for the native suite =="
    XDG_RUNTIME_DIR="$RUNTIME" \
    WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 \
    labwc -c "$RUNTIME/rc.xml" >"$ART/labwc.log" 2>&1 &
    LABWC_PID=$!

    SOCK=""
    for _ in $(seq 1 150); do
        SOCK=$(find "$RUNTIME" -maxdepth 1 -type s -printf '%f\n' 2>/dev/null | head -1)
        [[ -n "$SOCK" ]] && break
        kill -0 "$LABWC_PID" 2>/dev/null || break
        sleep 0.2
    done
    if [[ -z "$SOCK" ]]; then
        echo "test.sh: no compositor socket appeared" >&2
        cat "$ART/labwc.log" >&2 || true
        exit 1
    fi
    echo "compositor socket: $SOCK"

    echo "== running native_wayland_tests =="
    set +e
    XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$SOCK" \
        FLUIDO_TEST_ARTIFACTS="$ART" \
        "$BIN/native_wayland_tests" 2>&1 | tee "$ART/native_wayland_tests.log"
    NATIVE_RC=${PIPESTATUS[0]}
    set -e
    echo "native_wayland_tests: exit $NATIVE_RC"

    # The fixture captured the composited output itself during its run
    # (its teardown kills the compositor socket, so a post-run grim
    # could never capture); the harness verifies that artifact here.
    if [[ -s "$ART/wayland-native-output.png" ]]; then
        # The capture must hold actual content, not a uniform blank.
        python3 - "$ART/wayland-native-output.png" << 'PY' | tee "$ART/capture_check.log"
import sys
try:
    from PIL import Image
    image = Image.open(sys.argv[1]).convert("RGBA")
    colors = set()
    for pixel in image.getdata():
        colors.add(pixel)
        if len(colors) > 16:
            break
    if len(colors) > 1:
        print("wayland-native capture: content present "
              f"({len(colors)}+ distinct colors)")
        sys.exit(0)
    print("wayland-native capture: the output is a uniform blank")
    sys.exit(1)
except Exception as error:
    print(f"wayland-native capture check failed: {error}")
    sys.exit(1)
PY
    else
        echo "test.sh: the grim capture is missing" >&2
    fi

    # The translucency pair of the native fixture: capture A (the
    # translucent window hidden) and capture B (it re-presented). The
    # changed pixels are the window's composited region: the frost
    # content at half group opacity blends with the desktop, so a
    # substantial midrange population proves the alpha path reached
    # the compositor (opaque content would stay bright, a missing
    # window would change nothing).
    if [[ -s "$ART/translucency-hidden.png" && -s "$ART/translucency-shown.png" ]]; then
        python3 - "$ART/translucency-hidden.png" "$ART/translucency-shown.png" << 'PY' | tee "$ART/translucency_check.log"
import sys
try:
    from PIL import Image
    hidden = Image.open(sys.argv[1]).convert("RGBA")
    shown = Image.open(sys.argv[2]).convert("RGBA")
    if hidden.size != shown.size:
        print("translucency check failed: capture sizes differ")
        sys.exit(1)
    changed = 0
    midrange = 0
    pixel_hidden = hidden.load()
    pixel_shown = shown.load()
    for y in range(hidden.size[1]):
        for x in range(hidden.size[0]):
            before = pixel_hidden[x, y]
            after = pixel_shown[x, y]
            if before[:3] != after[:3]:
                changed += 1
                brightest = max(after[:3])
                if 15 <= brightest <= 190:
                    midrange += 1
    print(f"translucency check: {changed} changed pixels, "
          f"{midrange} of them blended midrange")
    if changed < 2000:
        print("translucency check failed: the translucent window "
              "presented no composited content")
        sys.exit(1)
    if midrange < 1000:
        print("translucency check failed: the window's content did "
              "not blend with the desktop (no alpha-composited "
              "midrange pixels)")
        sys.exit(1)
    sys.exit(0)
except Exception as error:
    print(f"translucency check failed: {error}")
    sys.exit(1)
PY
        TRANSPARENCY_RC=${PIPESTATUS[0]}
    else
        echo "test.sh: the translucency captures are missing" >&2
        TRANSPARENCY_RC=1
    fi

    if [[ "$NATIVE_RC" -ne 0 ]]; then
        echo "== wayland-native suite FAILED (fixture) ==" >&2
        exit "$NATIVE_RC"
    fi
    if [[ "$TRANSPARENCY_RC" -ne 0 ]]; then
        echo "== wayland-native suite FAILED (translucency) ==" >&2
        exit "$TRANSPARENCY_RC"
    fi
    echo "== wayland-native suite complete =="
    exit 0
fi

# --- atspi suite (Phase 6) -------------------------------------------------------
if [[ "$SUITE" == "atspi" ]]; then
    BIN="$ROOT/build/$PRESET/tests"
    [[ -x "$BIN/fluido_atspi_provider" ]] || { echo "test.sh: $BIN/fluido_atspi_provider not found (build first)" >&2; exit 1; }
    have labwc || { echo "test.sh: labwc is required" >&2; exit 1; }
    have dbus-run-session || { echo "test.sh: dbus (dbus-run-session) is required" >&2; exit 1; }
    python3 -c "import gi" 2>/dev/null || { echo "test.sh: python3-gi is required" >&2; exit 1; }

    ART="$ROOT/build/test-artifacts/atspi"
    mkdir -p "$ART"
    rm -f /tmp/fluido-atspi-client-done

    RUNTIME=$(mktemp -d)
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

    echo "== starting labwc (headless) for the atspi suite =="
    XDG_RUNTIME_DIR="$RUNTIME" \
    WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 \
    labwc -c "$RUNTIME/rc.xml" >"$ART/labwc.log" 2>&1 &
    LABWC_PID=$!
    SOCK=""
    for _ in $(seq 1 150); do
        SOCK=$(find "$RUNTIME" -maxdepth 1 -type s -printf '%f\n' 2>/dev/null | head -1)
        [[ -n "$SOCK" ]] && break
        kill -0 "$LABWC_PID" 2>/dev/null || break
        sleep 0.2
    done
    if [[ -z "$SOCK" ]]; then
        echo "test.sh: no compositor socket appeared" >&2
        cat "$ART/labwc.log" >&2 || true
        exit 1
    fi
    echo "compositor socket: $SOCK"

    # The isolated desktop bus: dbus-run-session carries the session bus;
    # the provider's org.a11y.Bus lookup activates the at-spi2 bus
    # launcher and registry (the real at-spi2-core services of the
    # installed system packages). The provider itself is a native
    # application of the compositor above; the client is a separate
    # process speaking the raw GDBus protocol.
    echo "== running the AT-SPI provider and client under an isolated session =="
    set +e
    export ATSPI_BIN="$BIN" ATSPI_ART="$ART" ATSPI_SOCK="$SOCK" ATSPI_RUNTIME="$RUNTIME"
    dbus-run-session -- sh -c '
        export NO_AT_BRIDGE=0
        rm -f /tmp/fluido-atspi-client-done
        XDG_RUNTIME_DIR="$ATSPI_RUNTIME" WAYLAND_DISPLAY="$ATSPI_SOCK" \
            "$ATSPI_BIN/fluido_atspi_provider" > "$ATSPI_ART/provider.log" 2>&1 &
        PROVIDER_PID=$!
        for _ in $(seq 1 200); do
            grep -q "serving" "$ATSPI_ART/provider.log" 2>/dev/null && break
            kill -0 "$PROVIDER_PID" 2>/dev/null || break
            sleep 0.1
        done
        python3 "'"$ROOT"'/tests/platform/atspi_client.py" > "$ATSPI_ART/client.log" 2>&1
        CLIENT_RC=$?
        wait "$PROVIDER_PID"
        PROVIDER_RC=$?
        exit $(( CLIENT_RC + PROVIDER_RC ))
    ' 2>&1 | tee "$ART/session.log"
    ATSPI_RC=${PIPESTATUS[0]}
    set -e
    echo "atspi suite: exit $ATSPI_RC"
    cat "$ART/provider.log" >&2 || true
    cat "$ART/client.log" >&2 || true

    if [[ "$ATSPI_RC" -ne 0 ]]; then
        echo "== atspi suite FAILED ==" >&2
        exit "$ATSPI_RC"
    fi
    echo "== atspi suite complete =="
    exit 0
fi
