#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Checks and installs the pinned prerequisites of Fluido on Debian 13
# (trixie).
#
# Usage: ./scripts/dependencies.sh [--install] [--suite foundation|all]
#   --install             install missing system packages (uses sudo where
#                         needed)
#   --suite foundation    require only the library toolchain (compiler,
#                         CMake, Ninja, Python, binutils) for the
#                         foundation build and tests
#   --suite all           (default) also require the Vulkan loader with
#                         software rendering, the text/substrate stack and
#                         a headless compositor for the Phase 0 probe
#                         suites
#
# The CMake configure step of the probes fetches and builds the pinned
# Dawn source itself; this script makes sure the toolchain and the system
# packages are in place.
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
INSTALL=0
SUITE="all"
while (($#)); do
    case "$1" in
        --install) INSTALL=1 ;;
        --suite) shift; SUITE="${1:?--suite requires a value}" ;;
        *) echo "dependencies.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

fail() { echo "dependencies.sh: $*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

case "$SUITE" in
    foundation|all) ;;
    *) fail "unknown suite '$SUITE' (foundation or all)" ;;
esac

echo "== Fluido dependencies (suite: $SUITE) =="

# --- System packages --------------------------------------------------------
# Library scope (every suite): toolchain, the checks of the test scripts
# (Python for the static checker, binutils nm/readelf for the export
# contract check), the Phase 4 text substrate stack the library links,
# the Phase 6 native host substrate stack the platform/linux domain links
# (Wayland client, xkbcommon, GIO/GDBus, the wayland-protocols XMLs and
# the scanner that generates the bindings at build time), and the
# deterministic DejaVu fixture font of the text tests.
PACKAGES=(
    build-essential cmake ninja-build git python3 pkg-config
    libicu-dev libfontconfig1-dev libharfbuzz-dev libfreetype-dev
    libwayland-dev libwayland-bin wayland-protocols libxkbcommon-dev
    libglib2.0-dev
    fonts-dejavu-core
    # The Phase 5 capture harness (tests/capture) encodes PNG snapshots;
    # zlib is a test-side substrate, never a libfluido dependency.
    zlib1g-dev
)
if [[ "$SUITE" == "all" ]]; then
    # Phase 0 probe scope: Vulkan with software rendering, the remaining
    # Linux substrate libraries, a headless compositor and capture client.
    PACKAGES+=(
        libvulkan1 mesa-vulkan-drivers libvulkan-dev vulkan-tools
        libgbm-dev libdrm-dev
        # Dawn's Vulkan backend includes the X11 windowing utilities, so
        # the X11 headers are a configure-time requirement of the pinned
        # build.
        libx11-dev libx11-xcb-dev
        labwc grim python3-pil
        # The Phase 6 native suites: the external clipboard clients
        # (distinct native processes of the exchange test) and the
        # isolated AT-SPI session (the a11y bus launcher and registry of
        # at-spi2-core, the D-Bus session, and the python GDBus client).
        # The native Wayland suites need the Vulkan adapter too (the
        # application fixtures render through the real Dawn device);
        # the isolated at-spi2 session provides the a11y bus services
        # (at-spi2-common arrives with at-spi2-core).
        wl-clipboard dbus at-spi2-core at-spi2-common python3-gi
    )
fi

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
# since the platform/linux domain of Phase 6 generates its protocol
# bindings at configure/build time.
for tool in cmake ninja g++ git python3 pkg-config nm readelf \
            wayland-scanner; do
    have "$tool" || fail "missing required tool: $tool (run with --install)"
done
XDG_SHELL_XML=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
[[ -f "$XDG_SHELL_XML" ]] || fail "xdg-shell protocol XML missing: $XDG_SHELL_XML"

if [[ "$SUITE" == "all" ]]; then
    for tool in labwc grim; do
        have "$tool" || fail "missing required tool: $tool (run with --install)"
    done
    VK_DRIVER=$(find /usr/share/vulkan/icd.d -name '*lvp*' -o -name '*lavapipe*' 2>/dev/null | head -1)
    [[ -n "$VK_DRIVER" ]] || fail "software Vulkan ICD (lavapipe) not found; install mesa-vulkan-drivers"
fi

echo "toolchain:"
g++ --version | head -1
cmake --version | head -1
ninja --version
git --version
if [[ "$SUITE" == "all" ]]; then
    echo "compositor: $(labwc --version 2>&1 | head -1 || echo labwc)"
    echo "capture client: $(grim --version 2>&1 | head -1 || dpkg-query -W -f'grim ${Version}' grim 2>/dev/null || echo grim)"
    echo "vulkan ICD: $VK_DRIVER"
fi

echo "== dependencies resolved =="
