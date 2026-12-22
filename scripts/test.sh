#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Runs the Fluido validation suites against an already-built tree
# (scripts/build.sh). The pipeline builds exactly once and this script
# consumes that build; it never initiates another framework build.
#
# Usage: scripts/test.sh --suite all|foundation|wayland-native|atspi|
#                          hardware [--preset NAME]
#   all           the aggregate of every regular development suite
#                 (foundation, wayland-native, atspi). Independent
#                 suites continue after an unrelated failure so one run
#                 reports every defect; the summary fails the run when
#                 any mandatory suite failed.
#   foundation    the ctest suite of every implemented domain (foundation
#                 through runtime, including the GPU and embedding
#                 fixtures) plus the static include/domain check with
#                 its negative fixture.
#   wayland-native
#                 the Phase 6 native application suite on the labwc
#                 harness: the demonstration-application smoke run, the
#                 real Application with a second native connection as
#                 the peer client (two windows, the popup with
#                 compositor-confirmed placement and dismissal, the
#                 layer-shell panel, the virtual-input keyboard/pointer,
#                 the compositor repeat policy, the input-method IME
#                 commit, a real drag-and-drop, output scales 1.5 and 2
#                 through wlr-output-management, the idle frame-schedule
#                 discipline, the wl-copy/wl-paste exchange and the
#                 disconnection teardown). The compositor-integrated
#                 gallery captures land in build/test-artifacts/gallery/
#                 native/ for the snapshot manifest.
#   atspi         the Phase 6 accessibility suite: the provider fixture
#                 under labwc and an isolated D-Bus session with the
#                 real at-spi2 registry, driven by the independent
#                 python GDBus client.
#   hardware      the hardware validation suite: fluido-diagnostics (the
#                 actual adapter/Vulkan/protocol/accessibility report)
#                 and the independent DMA-BUF producer/consumer fixture.
#                 The interop fixture's exit 3 records the capability
#                 absent on this adapter as PENDING HARDWARE VALIDATION
#                 (the owner-authorized open hardware gate), not a
#                 failure; exit 0 proves the interop.
#
# Suites must match the built project: foundation/wayland-native/atspi/
# all build with the library presets (ci-release, ci-sanitize); hardware
# builds with ci-release.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
SUITE=""
PRESET="ci-release"
have() { command -v "$1" >/dev/null 2>&1; }
while (($#)); do
    case "$1" in
        --suite) shift; SUITE="${1:?--suite requires a value}" ;;
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        *) echo "test.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

case "$SUITE" in
    all|foundation|wayland-native|atspi|hardware) ;;
    *) echo "test.sh: --suite all, foundation, wayland-native, atspi or hardware is required" >&2; exit 2 ;;
esac

case "$SUITE:$PRESET" in
    all:ci-release|foundation:ci-release|foundation:ci-sanitize) ;;
    wayland-native:ci-release|atspi:ci-release|hardware:ci-release) ;;
    *) echo "test.sh: preset '$PRESET' does not match suite '$SUITE'" >&2; exit 2 ;;
esac

RESULTS_DIR="$ROOT/build/test-results"
mkdir -p "$RESULTS_DIR"

# --- The labwc harness of the native suites --------------------------------
# Starts the headless compositor; sets LABWC_PID and COMPOSITOR_SOCKET.
start_labwc() {
    local log_dir="$1"
    RUNTIME=$(mktemp -d)
    chmod 700 "$RUNTIME"
    cat > "$RUNTIME/rc.xml" << 'XML'
<?xml version="1.0"?>
<labwc_config>
  <core>
    <decoration>client</decoration>
  </core>
  <!-- Cascade placement keeps each new toplevel at its requested size
       and offsets the later windows below the earlier ones; the
       default "auto" policy tiles a window to fill the headless
       output, which would stack the fixture windows on top of each
       other and hide the first window's input region from the sweep. -->
  <placement>
    <policy>cascade</policy>
  </placement>
</labwc_config>
XML
    XDG_RUNTIME_DIR="$RUNTIME" \
    WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 \
    labwc -c "$RUNTIME/rc.xml" >"$log_dir/labwc.log" 2>&1 &
    LABWC_PID=$!
    COMPOSITOR_SOCKET=""
    local i
    for i in $(seq 1 150); do
        COMPOSITOR_SOCKET=$(find "$RUNTIME" -maxdepth 1 -type s -printf '%f\n' 2>/dev/null | head -1)
        [[ -n "$COMPOSITOR_SOCKET" ]] && return 0
        kill -0 "$LABWC_PID" 2>/dev/null || break
        sleep 0.2
    done
    echo "test.sh: no compositor socket appeared" >&2
    cat "$log_dir/labwc.log" >&2 || true
    return 1
}

stop_labwc() {
    [[ -n "${LABWC_PID:-}" ]] && kill "$LABWC_PID" 2>/dev/null || true
    LABWC_PID=""
    [[ -n "${RUNTIME:-}" ]] && rm -rf "$RUNTIME"
    RUNTIME=""
}

# --- foundation suite ---------------------------------------------------------
# Returns nonzero on failure (the aggregate continues).
suite_foundation() {
    local BUILD="$ROOT/build/$PRESET"
    [[ -f "$BUILD/build.ninja" ]] || {
        echo "test.sh: $BUILD is not configured; run scripts/build.sh --preset $PRESET" >&2
        return 1
    }
    if [[ "$PRESET" == "ci-sanitize" ]]; then
        # Third-party process-lifetime state of the sanitizer run (the
        # documented ASan-runtime-internal allocations; see the header of
        # sanitizer_third_party.supp). Every application leak stays fully
        # reported.
        export LSAN_OPTIONS="suppressions=$SCRIPT_DIR/sanitizer_third_party.supp"
    fi
    echo "== library tests (foundation through runtime; preset: $PRESET) =="
    ctest --test-dir "$BUILD" --output-on-failure || return 1

    echo "== static include/domain check =="
    python3 "$SCRIPT_DIR/check_dependencies.py" --root "$ROOT" || return 1
    echo "== checker self-test (negative fixture) =="
    python3 "$SCRIPT_DIR/check_dependencies.py" --self-test || return 1
    echo "== foundation suite complete =="
    return 0
}

# --- wayland-native suite ------------------------------------------------------
# Returns nonzero on failure (the aggregate continues). The compositor-
# integrated gallery captures land in build/test-artifacts/gallery/native/.
suite_wayland_native() {
    local BIN="$ROOT/build/$PRESET/tests"
    local APPS="$ROOT/build/$PRESET/apps"
    local LOG="$ROOT/build/test-artifacts/wayland-native"
    local GALLERY_NATIVE="$ROOT/build/test-artifacts/gallery/native"
    [[ -x "$BIN/native_wayland_tests" ]] || {
        echo "test.sh: $BIN/native_wayland_tests not found (build first)" >&2; return 1; }
    [[ -x "$APPS/fluido-demo" ]] || {
        echo "test.sh: $APPS/fluido-demo not found (build first)" >&2; return 1; }
    have labwc || { echo "test.sh: labwc is required" >&2; return 1; }
    have wl-copy wl-paste || { echo "test.sh: wl-clipboard is required" >&2; return 1; }
    have grim || { echo "test.sh: grim is required" >&2; return 1; }

    mkdir -p "$LOG" "$GALLERY_NATIVE"

    start_labwc "$LOG" || return 1
    trap stop_labwc RETURN

    # The demonstration-application smoke run: the shipped binary presents
    # its two windows on the compositor for a bounded interval; the harness
    # captures the composited output WHILE it is alive (its windows are
    # destroyed when it quits), then waits for its bounded self-exit.
    echo "== demonstration application smoke run =="
    local DEMO_RC=0
    XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$COMPOSITOR_SOCKET" \
        timeout 60 "$APPS/fluido-demo" --quit-after-ms 5000 \
        > "$LOG/fluido-demo.log" 2>&1 &
    local DEMO_PID=$!
    # A bounded settle for the configure/present cycle of both windows.
    sleep 3
    # grim writes to the explicit output path (a redirected stdout with
    # no destination argument leaves an empty file while exiting zero).
    XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$COMPOSITOR_SOCKET" \
        sh -c "grim -c '$GALLERY_NATIVE/native-demo.png'" \
        2> "$LOG/grim-demo.log" || {
            echo "test.sh: the demonstration capture failed" >&2
            kill "$DEMO_PID" 2>/dev/null || true
            wait "$DEMO_PID" 2>/dev/null || true
            return 1
        }
    [[ -s "$GALLERY_NATIVE/native-demo.png" ]] || {
        echo "test.sh: the demonstration capture is empty" >&2
        kill "$DEMO_PID" 2>/dev/null || true
        wait "$DEMO_PID" 2>/dev/null || true
        return 1
    }
    wait "$DEMO_PID" || DEMO_RC=$?
    if ((DEMO_RC == 124)); then
        echo "test.sh: the demonstration application hit the smoke-run bound" >&2
        DEMO_RC=1
    fi
    if ((DEMO_RC != 0)); then
        echo "test.sh: the demonstration application failed (exit $DEMO_RC)" >&2
        cat "$LOG/fluido-demo.log" >&2 || true
        return 1
    fi

    echo "== running native_wayland_tests =="
    local NATIVE_RC=0
    # The fixture is bounded: a silent hang (the reader-count defect of
    # the 2026-12-21 session) must surface as a failure, never stall a
    # validation run. A healthy full pass stays far below this bound.
    XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$COMPOSITOR_SOCKET" \
        FLUIDO_TEST_ARTIFACTS="$GALLERY_NATIVE" \
        timeout --signal=TERM 300 \
        "$BIN/native_wayland_tests" 2>&1 | tee "$LOG/native_wayland_tests.log"
    NATIVE_RC=${PIPESTATUS[0]}
    if ((NATIVE_RC == 124)); then
        echo "test.sh: the native fixture exceeded its execution bound" >&2
        NATIVE_RC=1
    fi
    echo "native_wayland_tests: exit $NATIVE_RC"

    # The fixture captured the composited output itself during its run
    # (its teardown kills the compositor socket, so a post-run grim
    # could never capture); the harness verifies the artifacts here.
    local CHECK_RC=0
    python3 - "$GALLERY_NATIVE" "$LOG" << 'PY' || CHECK_RC=$?
import sys
try:
    from PIL import Image
except Exception as error:
    print(f"capture check failed: {error}")
    sys.exit(1)

gallery, log = sys.argv[1], sys.argv[2]

# The content rule: a composited capture holds actual content, not a
# uniform blank.
def content(path, label):
    image = Image.open(path).convert("RGBA")
    colors = set()
    for pixel in image.getdata():
        colors.add(pixel)
        if len(colors) > 16:
            break
    if len(colors) <= 1:
        print(f"{label}: the output is a uniform blank")
        return False
    print(f"{label}: content present ({len(colors)}+ distinct colors)")
    return True

ok = True
for name, label in [
    ("native-demo.png", "demonstration capture"),
    ("wayland-native-output.png", "full-output capture"),
    ("native-popup-open.png", "popup-open capture"),
    ("native-scale-150.png", "scale-1.5 capture"),
    ("native-scale-200.png", "scale-2 capture"),
]:
    path = f"{gallery}/{name}"
    try:
        if not content(path, label):
            ok = False
    except Exception as error:
        print(f"{label}: missing or unreadable ({error})")
        ok = False

# The translucency pair: capture A (the translucent window hidden) and
# capture B (it re-presented). The changed pixels are the window's
# composited region: the frost content at half group opacity blends with
# the desktop, so a substantial midrange population proves the alpha
# path reached the compositor.
try:
    hidden = Image.open(f"{gallery}/translucency-hidden.png").convert("RGBA")
    shown = Image.open(f"{gallery}/translucency-shown.png").convert("RGBA")
    if hidden.size != shown.size:
        print("translucency check failed: capture sizes differ")
        ok = False
    else:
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
            ok = False
        if midrange < 1000:
            print("translucency check failed: the window's content did "
                  "not blend with the desktop (no alpha-composited "
                  "midrange pixels)")
            ok = False
except Exception as error:
    print(f"translucency check failed: {error}")
    ok = False

sys.exit(0 if ok else 1)
PY

    if ((NATIVE_RC != 0)); then
        echo "== wayland-native suite FAILED (fixture) ==" >&2
        return "$NATIVE_RC"
    fi
    if ((CHECK_RC != 0)); then
        echo "== wayland-native suite FAILED (capture verification) ==" >&2
        return "$CHECK_RC"
    fi
    echo "== wayland-native suite complete =="
    return 0
}

# --- atspi suite ---------------------------------------------------------------
# Returns nonzero on failure (the aggregate continues).
suite_atspi() {
    local BIN="$ROOT/build/$PRESET/tests"
    local ART="$ROOT/build/test-artifacts/atspi"
    [[ -x "$BIN/fluido_atspi_provider" ]] || {
        echo "test.sh: $BIN/fluido_atspi_provider not found (build first)" >&2; return 1; }
    have labwc || { echo "test.sh: labwc is required" >&2; return 1; }
    have dbus-run-session || { echo "test.sh: dbus (dbus-run-session) is required" >&2; return 1; }
    python3 -c "import gi" 2>/dev/null || { echo "test.sh: python3-gi is required" >&2; return 1; }

    mkdir -p "$ART"
    rm -f /tmp/fluido-atspi-client-done

    start_labwc "$ART" || return 1
    trap stop_labwc RETURN

    # The isolated desktop bus: dbus-run-session carries the session bus;
    # the provider's org.a11y.Bus lookup activates the at-spi2 bus
    # launcher and registry (the real at-spi2-core services of the
    # installed system packages). The provider itself is a native
    # application of the compositor above; the client is a separate
    # process speaking the raw GDBus protocol.
    echo "== running the AT-SPI provider and client under an isolated session =="
    local ATSPI_RC=0
    export ATSPI_BIN="$BIN" ATSPI_ART="$ART" ATSPI_SOCK="$COMPOSITOR_SOCKET" ATSPI_RUNTIME="$RUNTIME"
    dbus-run-session -- sh -c '
        export NO_AT_BRIDGE=0
        rm -f /tmp/fluido-atspi-client-done
        XDG_RUNTIME_DIR="$ATSPI_RUNTIME" WAYLAND_DISPLAY="$ATSPI_SOCK" \
            "$ATSPI_BIN/fluido_atspi_provider" > "$ATSPI_ART/provider.log" 2>&1 &
        PROVIDER_PID=$!
        for _ in $(seq 1 200); do
            grep -q "application started" "$ATSPI_ART/provider.log" 2>/dev/null && break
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
    echo "atspi suite: exit $ATSPI_RC"
    cat "$ART/provider.log" >&2 || true
    cat "$ART/client.log" >&2 || true

    if ((ATSPI_RC != 0)); then
        echo "== atspi suite FAILED ==" >&2
        return "$ATSPI_RC"
    fi
    echo "== atspi suite complete =="
    return 0
}

# --- hardware suite -------------------------------------------------------------
# Returns nonzero only on unexpected failures: the interop fixture's
# exit 3 (capability absent on this adapter) records the owner-authorized
# open hardware gate as PENDING HARDWARE VALIDATION.
suite_hardware() {
    local BIN="$ROOT/build/$PRESET/tests"
    local APPS="$ROOT/build/$PRESET/apps"
    local ART="$ROOT/build/test-artifacts/hardware"
    [[ -x "$APPS/fluido-diagnostics" ]] || {
        echo "test.sh: $APPS/fluido-diagnostics not found (build first)" >&2; return 1; }
    [[ -x "$BIN/dmabuf_interop" ]] || {
        echo "test.sh: $BIN/dmabuf_interop not found (build first)" >&2; return 1; }
    mkdir -p "$ART"

    echo "== hardware diagnostics =="
    "$APPS/fluido-diagnostics" --output "$ART/diagnostics.txt" \
        2>&1 | tee "$ART/diagnostics-run.log" || {
            echo "test.sh: the diagnostics run failed" >&2; return 1; }

    echo "== independent DMA-BUF producer/consumer fixture =="
    local INTEROP_RC=0
    "$BIN/dmabuf_interop" 2>&1 | tee "$ART/dmabuf_interop.log"
    INTEROP_RC=${PIPESTATUS[0]}
    if ((INTEROP_RC == 0)); then
        echo "GATE  dmabuf interop: PROVEN in this environment" | tee -a "$ART/hardware-gate.txt"
    elif ((INTEROP_RC == 3)); then
        echo "GATE  dmabuf interop: PENDING HARDWARE VALIDATION (capability absent on this adapter; the fixture ships in the testing package for the owner's hardware)" | tee -a "$ART/hardware-gate.txt"
    else
        echo "test.sh: dmabuf_interop failed unexpectedly (exit $INTEROP_RC)" >&2
        return "$INTEROP_RC"
    fi
    echo "== hardware suite complete =="
    return 0
}

# --- The aggregate --------------------------------------------------------------
run_and_record() {
    local name="$1"
    shift
    local rc=0
    "$@" > "$RESULTS_DIR/$name.log" 2>&1 || rc=$?
    # Replay the suite's output for the workflow log, then record status.
    cat "$RESULTS_DIR/$name.log"
    if ((rc == 0)); then
        echo "PASS" > "$RESULTS_DIR/$name.status"
    else
        echo "FAIL (exit $rc)" > "$RESULTS_DIR/$name.status"
    fi
    return "$rc"
}

case "$SUITE" in
    foundation)
        suite_foundation
        ;;
    wayland-native)
        suite_wayland_native
        ;;
    atspi)
        suite_atspi
        ;;
    hardware)
        suite_hardware
        ;;
    all)
        # Independent suites continue after unrelated failures so a
        # single run reports every defect; the aggregate fails when any
        # mandatory suite failed.
        FAILURES=0
        run_and_record foundation suite_foundation || FAILURES=$((FAILURES + 1))
        run_and_record wayland-native suite_wayland_native || FAILURES=$((FAILURES + 1))
        run_and_record atspi suite_atspi || FAILURES=$((FAILURES + 1))
        echo "== aggregate summary =="
        for status_file in "$RESULTS_DIR"/*.status; do
            printf '  %-20s %s\n' "$(basename "$status_file" .status)" "$(cat "$status_file")"
        done | tee "$RESULTS_DIR/summary.txt"
        if ((FAILURES > 0)); then
            echo "== aggregate FAILED: $FAILURES suite(s) ==" >&2
            exit 1
        fi
        echo "== aggregate complete: all suites passed =="
        exit 0
        ;;
esac
