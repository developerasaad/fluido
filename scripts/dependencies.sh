#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE for details.

# Checks and installs the pinned prerequisites of the Phase 0 probes on
# Debian 13 (trixie). The CMake configure step fetches and builds the
# pinned Dawn source itself; this script makes sure the toolchain, the
# Vulkan loader with software rendering, a headless compositor and the
# substrate-library system packages are in place.
#
# Usage: ./scripts/dependencies.sh [--install]
#   --install   install missing system packages (uses sudo where needed)
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
INSTALL=0
for arg in "$@"; do
    case "$arg" in
        --install) INSTALL=1 ;;
        *) echo "dependencies.sh: unknown argument: $arg" >&2; exit 2 ;;
    esac
done

fail() { echo "dependencies.sh: $*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

echo "== Fluido Phase 0 dependencies =="

# --- System packages --------------------------------------------------------
PACKAGES=(
    build-essential cmake ninja-build git python3 pkg-config
    libvulkan1 mesa-vulkan-drivers libvulkan-dev vulkan-tools
    libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev
    libicu-dev libfontconfig1-dev libharfbuzz-dev libfreetype-dev
    libglib2.0-dev libgbm-dev libdrm-dev
    # Dawn's Vulkan backend includes the X11 windowing utilities, so the
    # X11 headers are a configure-time requirement of the pinned build.
    libx11-dev libx11-xcb-dev
    labwc grim python3-pil
)

if [[ "$INSTALL" == 1 ]]; then
    have apt-get || fail "--install requires apt-get on a Debian-based system"
    if [[ "$(id -u)" == 0 ]]; then
        APT="apt-get"
    elif have sudo; then
        APT="sudo apt-get"
    else
        fail "--install needs root or sudo"
    fi
    $APT update
    $APT install -y --no-install-recommends "${PACKAGES[@]}"
fi

# --- Verification -----------------------------------------------------------
for tool in cmake ninja g++ git python3 pkg-config; do
    have "$tool" || fail "missing required tool: $tool (run with --install)"
done
for tool in wayland-scanner labwc grim; do
    have "$tool" || fail "missing required tool: $tool (run with --install)"
done

XDG_SHELL_XML=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
[[ -f "$XDG_SHELL_XML" ]] || fail "xdg-shell protocol XML missing: $XDG_SHELL_XML"
VK_DRIVER=$(find /usr/share/vulkan/icd.d -name '*lvp*' -o -name '*lavapipe*' 2>/dev/null | head -1)
[[ -n "$VK_DRIVER" ]] || fail "software Vulkan ICD (lavapipe) not found; install mesa-vulkan-drivers"

echo "toolchain:"
g++ --version | head -1
cmake --version | head -1
ninja --version
git --version
echo "compositor: $(labwc --version 2>&1 | head -1 || echo labwc)"
echo "capture client: $(grim --version 2>&1 | head -1 || dpkg-query -W -f'grim ${Version}' grim 2>/dev/null || echo grim)"
echo "vulkan ICD: $VK_DRIVER"

echo "== dependencies resolved =="
