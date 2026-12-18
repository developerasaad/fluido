#!/usr/bin/env bash
# Checks and installs the pinned prerequisites of Fluido. The CMake configure
# step fetches and builds the pinned source dependencies (SDL3, FreeType,
# HarfBuzz, Dawn) itself; this script makes sure the toolchain and system
# packages are in place, and sets up a shared download/build cache.
#
# Usage: ./scripts/dependencies.sh [--release|--debug] [--install]
#   --install   install missing system packages (needs sudo where required)
set -Eeuo pipefail
IFS=$'\n\t'

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
CONFIG="release"
INSTALL=0
for arg in "$@"; do
    case "$arg" in
        --release) CONFIG="release" ;;
        --debug) CONFIG="debug" ;;
        --install) INSTALL=1 ;;
        *) echo "unknown argument: $arg" >&2; exit 2 ;;
    esac
done

fail() { echo "dependencies.sh: $*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

echo "== Fluido dependencies ($CONFIG) =="

# --- System packages --------------------------------------------------------
# Provisioning runs first so --install can provide ninja and the toolchain
# prerequisites before the checks below verify them.
OS=$(uname -s)
case "$OS" in
    Linux)
        # libicu: text segmentation and bidi. libvulkan1 +
        # mesa-vulkan-drivers: the loader and lavapipe for headless
        # rendering. X11/Wayland/xkbcommon and the X extensions: the
        # windowed host (SDL3 needs them for the window, the cursor and
        # the key maps; libx11-xcb-dev is also what Dawn's X11 windowing
        # code includes). libfontconfig: font discovery. libglib2.0-dev:
        # the GDBus transport of the Linux screen reader bridge.
        PACKAGES=(libicu-dev libfontconfig1-dev libglib2.0-dev libvulkan1
            libx11-dev libx11-xcb-dev libxcursor-dev libxext-dev libxfixes-dev
            libxi-dev libxrandr-dev libxss-dev libxtst-dev libwayland-dev
            libxkbcommon-dev libxkbcommon-x11-dev mesa-vulkan-drivers)
        have ninja || PACKAGES=(ninja-build "${PACKAGES[@]}")
        if [[ "$INSTALL" == 1 ]] && have apt-get; then
            sudo apt-get update
            sudo apt-get install -y "${PACKAGES[@]}"
        else
            MISSING=()
            for p in "${PACKAGES[@]}"; do
                dpkg -s "$p" >/dev/null 2>&1 || MISSING+=("$p")
            done
            if ((${#MISSING[@]})); then
                echo "missing system packages: ${MISSING[*]}"
                echo "install them with: sudo apt-get install -y ${MISSING[*]}"
                [[ "$INSTALL" == 1 ]] || fail "run with --install to install them"
            fi
        fi
        ;;
    Darwin)
        have brew || fail "Homebrew is required on macOS (https://brew.sh)"
        BREW=(icu4c)
        have ninja || BREW=(ninja "${BREW[@]}")
        if [[ "$INSTALL" == 1 ]]; then
            brew install "${BREW[@]}"
        else
            for f in "${BREW[@]}"; do
                brew list "$f" >/dev/null 2>&1 \
                    || echo "note: brew install $f (run with --install)"
            done
        fi
        ;;
    MINGW*|MSYS*|CYGWIN*)
        # MSVC, CMake, Ninja and the Windows SDK are provided by the
        # environment (see scripts/msvc-env.sh); ICU ships with the
        # Windows 10 SDK (19041+).
        ;;
    *)
        echo "note: unrecognized system $OS; assuming prerequisites are present"
        ;;
esac

# --- Build toolchain --------------------------------------------------------
have cmake || fail "CMake >= 3.25 is required (https://cmake.org/download/)"
have ninja || fail "Ninja is required (https://ninja-build.org)"
have python3 || have python || fail "Python 3 is required (Dawn and HarfBuzz use it)"
cmake --version | head -1
ninja --version

# A C++23 compiler.
cat > "$ROOT/build-compiler-check.cpp" <<'EOF'
#include <version>
#if !defined(__cpp_concepts) || __cpp_concepts < 201907L
#error "no C++20 concepts"
#endif
int main() { return 0; }
EOF
mkdir -p "$ROOT/build"
CXXC="${CXX:-}"
if [[ -z "$CXXC" ]]; then
    for c in g++ clang++ cl; do have "$c" && CXXC="$c" && break; done
fi
[[ -n "$CXXC" ]] || fail "no C++ compiler found (g++/clang++/cl)"
echo "compiler: $CXXC"

# --- Shared dependency cache ------------------------------------------------
# FetchContent and the dependency builds are cached here, keyed by the pins
# in cmake/dependencies.cmake. CI restores and saves this directory.
export FLUIDO_DEP_CACHE="${FLUIDO_DEP_CACHE:-$HOME/.cache/fluido}"

echo "dependency cache: $FLUIDO_DEP_CACHE"

# --- Reference checkout for comparison jobs ----------------------------------
# The pinned rust-glass revision, cloned read-only when missing.
if [[ ! -d "$ROOT/reference/.git" ]]; then
    echo "reference checkout missing; CI comparison jobs clone it themselves."
fi

echo "== dependencies ready =="
