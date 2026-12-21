#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Checks and installs the pinned prerequisites of Fluido on Debian 13
# (trixie): the toolchain of the one release build, the substrate
# libraries the library links, the headless compositor environment of
# the native suites and the packaging tools of the testing ZIP.
#
# Usage: ./scripts/dependencies.sh [--install]
#   --install   install the missing system packages (uses sudo where
#               needed); without it the script only verifies
#
# The CMake configure step of the project fetches and builds the pinned
# Dawn source itself; this script makes sure the toolchain and the
# system packages are in place. One complete set serves the whole
# pipeline: the library and its tests (including the DMA-BUF interop
# fixture, whose producer side links the system Vulkan loader and GBM
# directly), the native compositor suites, the capture verification and
# the runtime ZIP.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
INSTALL=0
while (($#)); do
    case "$1" in
        --install) INSTALL=1 ;;
        *) echo "dependencies.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

fail() { echo "dependencies.sh: $*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

echo "== Fluido dependencies =="

# --- System packages --------------------------------------------------------
# The toolchain, the checks of the test scripts (Python for the static
# checker and the capture verification, binutils nm/readelf for the
# export contract check), the text substrate stack the text domain
# links, the native host substrate stack the platform/linux domain
# links (Wayland client, xkbcommon, GIO/GDBus, the wayland-protocols
# XMLs and the scanner that generates the bindings at build time), the
# deterministic DejaVu fixture font of the text tests, zlib of the
# capture harness's PNG encoder (test-side, never a libfluido
# dependency), the Vulkan loader with the software adapter of CI and
# the GBM development package of the DMA-BUF interop fixture's
# independent producer side.
PACKAGES=(
    build-essential cmake ninja-build git python3 pkg-config zip unzip
    libicu-dev libfontconfig1-dev libharfbuzz-dev libfreetype-dev
    libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev
    libglib2.0-dev
    fonts-dejavu-core
    zlib1g-dev
    libvulkan1 mesa-vulkan-drivers libvulkan-dev vulkan-tools
    libgbm-dev libdrm-dev
    # Dawn's Vulkan backend includes the X11 windowing utilities, so
    # the X11 headers are a configure-time requirement of the pinned
    # build.
    libx11-dev libx11-xcb-dev
    # The headless compositor environment of the native suites and the
    # capture client.
    labwc grim python3-pil
    # The external clipboard clients (distinct native processes of the
    # exchange test) and the isolated AT-SPI session (the a11y bus
    # launcher and registry of at-spi2-core, the D-Bus session, and the
    # python GDBus client).
    wl-clipboard dbus at-spi2-core at-spi2-common python3-gi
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
# wayland-scanner and the xdg-shell XML are library-build requirements
# since the platform/linux domain generates its protocol bindings at
# configure/build time.
for tool in cmake ninja g++ git python3 pkg-config nm readelf \
            wayland-scanner zip unzip; do
    have "$tool" || fail "missing required tool: $tool (run with --install)"
done
XDG_SHELL_XML=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
[[ -f "$XDG_SHELL_XML" ]] || fail "xdg-shell protocol XML missing: $XDG_SHELL_XML"

for tool in labwc grim; do
    have "$tool" || fail "missing required tool: $tool (run with --install)"
done
VK_DRIVER=$(find /usr/share/vulkan/icd.d -name '*lvp*' -o -name '*lavapipe*' 2>/dev/null | head -1)
[[ -n "$VK_DRIVER" ]] || fail "software Vulkan ICD (lavapipe) not found; install mesa-vulkan-drivers"
python3 -c "import gi" 2>/dev/null || fail "python3-gi is required for the atspi suite"

echo "toolchain:"
g++ --version | head -1
cmake --version | head -1
ninja --version
git --version
echo "compositor: $(labwc --version 2>&1 | head -1 || echo labwc)"
echo "capture client: $(grim --version 2>&1 | head -1 || dpkg-query -W -f'grim ${Version}' grim 2>/dev/null || echo grim)"
echo "vulkan ICD: $VK_DRIVER"

echo "== dependencies resolved =="
