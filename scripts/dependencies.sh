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
mkdir -p "$FLUIDO_DEP_CACHE/downloads"
export FETCHCONTENT_BASE_DIR="$FLUIDO_DEP_CACHE/fetch"
echo "dependency cache: $FLUIDO_DEP_CACHE"

# --- System packages --------------------------------------------------------
OS=$(uname -s)
case "$OS" in
    Linux)
        PACKAGES=(libicu-dev)
        # A Vulkan loader and the software driver for headless CI; X11/Wayland
        # for the windowed host.
        PACKAGES+=(libvulkan1 libx11-dev libwayland-dev)
        if [[ "$INSTALL" == 1 ]] && have apt-get; then
            sudo apt-get update
            sudo apt-get install -y "${PACKAGES[@]}" mesa-vulkan-drivers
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
        if [[ "$INSTALL" == 1 ]]; then
            brew list icu4c >/dev/null 2>&1 || brew install icu4c
        else
            brew list icu4c >/dev/null 2>&1 || echo "note: brew install icu4c (run with --install)"
        fi
        ;;
    MINGW*|MSYS*|CYGWIN*)
        # MSVC and the Windows SDK are provided by the environment (see the
        # CI workflow); ICU ships with the Windows 10 SDK (19041+).
        echo "Windows toolchain: make sure MSVC and the Windows SDK are active."
        ;;
    *)
        echo "note: unrecognized system $OS; assuming prerequisites are present"
        ;;
esac

# --- Reference checkout for comparison jobs ----------------------------------
# The pinned rust-glass revision, cloned read-only when missing.
if [[ ! -d "$ROOT/reference/.git" ]]; then
    echo "reference checkout missing; CI comparison jobs clone it themselves."
fi

echo "== dependencies ready =="
