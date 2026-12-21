#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# The self-contained runner of the Fluido testing package: it verifies
# the runtime prerequisites, resolves the shipped libraries relative to
# this directory and runs the shipped test suite of the framework. No
# rebuild, no development tools, no root privileges; the system's own
# Vulkan driver and Wayland session are used as they are.
#
# Usage: ./run.sh
set -u

PKG_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
TESTS="$PKG_DIR/tests"
LIB="$PKG_DIR/lib"

echo "== Fluido testing package =="

# --- Runtime prerequisites -----------------------------------------------------
MISSING=()

report_missing_library() {
    local binary="$1"
    local missing
    missing=$(ldd "$binary" 2>/dev/null | grep 'not found' || true)
    if [[ -n "$missing" ]]; then
        echo "  missing shared libraries for $(basename "$binary") (install them with apt):"
        echo "$missing" | sed 's/^/    /'
        MISSING+=("$(basename "$binary")")
    fi
}

for binary in "$PKG_DIR/bin/fluido-demo" \
              "$PKG_DIR/bin/fluido-diagnostics" \
              "$TESTS"/*; do
    [[ -x "$binary" ]] || continue
    report_missing_library "$binary"
done

if ((${#MISSING[@]})); then
    echo "  prerequisite failure: resolve the missing libraries above (Debian 13:"
    echo "  apt install libwayland-client0 libxkbcommon0 libglib2.0-0t64"
    echo "  libicu76 libharfbuzz0b libfreetype6 libfontconfig1) and run again"
    exit 1
fi

VULKAN_PRESENT=1
if ! command -v vulkaninfo >/dev/null 2>&1 && \
   ! ls /usr/share/vulkan/icd.d/*.json >/dev/null 2>&1; then
    VULKAN_PRESENT=0
    echo "  Vulkan loader/ICD not found: the GPU test group will be skipped"
    echo "  (install mesa-vulkan-drivers for a software adapter)"
fi

FONTS_PRESENT=1
if ! command -v fc-match >/dev/null 2>&1 || \
   [[ -z "$(fc-match sans 2>/dev/null)" ]]; then
    FONTS_PRESENT=0
    echo "  Fontconfig fonts not found: the text test group will be skipped"
    echo "  (install fonts-dejavu-core)"
fi

echo "  package directory: $PKG_DIR"
echo "  runtime library resolution: \$LD_LIBRARY_PATH=$LIB"

export LD_LIBRARY_PATH="$LIB${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# --- The test groups ----------------------------------------------------------------
# Pure CPU tests of the implemented domains (no GPU, no fonts).
CPU_TESTS=(
    foundation_color_tests
    foundation_error_tests
    foundation_geometry_tests
    foundation_identity_tests
    foundation_time_tests
    foundation_transform_tests
    foundation_version_tests
    animation_tests
    appearance_tests
    graphics_path_tests
    graphics_raster_tests
    graphics_painter_tests
    graphics_damage_tests
    graphics_image_tests
    graphics_material_tests
    ui_view_tests
    accessibility_semantics_tests
)

# Text and layout tests (Fontconfig fonts required).
FONT_TESTS=(
    text_tests
    text_buffer_tests
    ui_layout_tests
)

# GPU tests through the real Dawn/Vulkan renderer (a working Vulkan
# adapter required; a software adapter is valid for correctness).
GPU_TESTS=(
    graphics_render_tests
    material_render_tests
    text_render_tests
    runtime_tests
    headless_render_tests
    editing_integration_tests
    embedding_tests
)

FAILED=()
SKIPPED=0

run_group() {
    local label="$1"
    shift
    local names=("$@")
    echo "== $label =="
    local name
    for name in "${names[@]}"; do
        local binary="$TESTS/$name"
        if [[ ! -x "$binary" ]]; then
            echo "  SKIP $name (not in this package)"
            SKIPPED=$((SKIPPED + 1))
            continue
        fi
        if "$binary" > "$PKG_DIR/results-$name.log" 2>&1; then
            echo "  PASS $name"
        else
            echo "  FAIL $name (see results-$name.log)"
            FAILED+=("$name")
        fi
    done
}

run_group "CPU tests" "${CPU_TESTS[@]}"
if ((FONTS_PRESENT)); then
    run_group "text tests" "${FONT_TESTS[@]}"
else
    SKIPPED=$((SKIPPED + ${#FONT_TESTS[@]}))
fi
if ((VULKAN_PRESENT)); then
    run_group "GPU tests" "${GPU_TESTS[@]}"
    echo "== the offscreen snapshot gallery on this machine =="
    mkdir -p "$PKG_DIR/captures-run"
    if "$TESTS/fluido_capture" --output "$PKG_DIR/captures-run" \
            > "$PKG_DIR/results-fluido_capture.log" 2>&1; then
        echo "  PASS fluido_capture (gallery in captures-run/)"
    else
        echo "  FAIL fluido_capture (see results-fluido_capture.log)"
        FAILED+=("fluido_capture")
    fi
    echo "== the independent DMA-BUF interop fixture =="
    local_rc=0
    "$TESTS/dmabuf_interop" > "$PKG_DIR/results-dmabuf_interop.log" 2>&1 \
        || local_rc=$?
    if ((local_rc == 0)); then
        echo "  PROVEN dmabuf interop on this adapter"
    elif ((local_rc == 3)); then
        echo "  PENDING HARDWARE VALIDATION dmabuf interop (this adapter"
        echo "  lacks the external-memory capability; the gate stays open"
        echo "  for capable hardware)"
    else
        echo "  FAIL dmabuf_interop (see results-dmabuf_interop.log)"
        FAILED+=("dmabuf_interop")
    fi
else
    SKIPPED=$((SKIPPED + ${#GPU_TESTS[@]} + 2))
fi

# --- The summary -----------------------------------------------------------------------
echo
echo "== summary =="
if ((${#FAILED[@]} == 0)); then
    echo "  all runnable tests passed ($SKIPPED skipped)"
    echo
    echo "  Interactive demonstration:  $PKG_DIR/bin/fluido-demo"
    echo "  Hardware diagnostics:       $PKG_DIR/bin/fluido-diagnostics"
    echo "  The compositor-integrated fixtures (native_wayland_tests,"
    echo "  fluido_atspi_provider) run only inside a disposable wlroots"
    echo "  compositor session - see README.txt."
    exit 0
fi
printf '  FAILED: %s\n' "${FAILED[@]}"
exit 1
