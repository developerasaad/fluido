#!/usr/bin/env bash
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# The packaging script of Fluido. Both modes consume the EXISTING build
# tree (scripts/build.sh --preset ci-release); neither mode ever starts
# another framework build.
#
# Usage: scripts/package.sh --verify-sdk | --runtime-zip
#            [--preset ci-release] [--stage DIR] [--output FILE]
#   --verify-sdk   stage the install into a clean prefix, verify the
#                  installed layout (library, versioned links, every
#                  public header, the CMake package), then build and run
#                  the independent consumer against it with only the
#                  prefix visible (IMPLEMENTATION.txt 7.3: the
#                  installed-SDK subgate).
#   --runtime-zip  assemble the ready-to-run testing package
#                  fluido-linux-x86_64.zip from the built binaries: the
#                  demonstration and diagnostics applications, the
#                  runtime library with its versioned links, the test
#                  executables, the reference snapshot gallery and the
#                  license payload; then verify the extracted package in
#                  a clean directory by executing its run.sh (no rebuild,
#                  relative library resolution only).
#   --preset       library build preset (default ci-release)
#   --stage DIR    keep the staged install/package tree in DIR
#   --output FILE  the ZIP location (default build/package/
#                  fluido-linux-x86_64.zip)
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="ci-release"
STAGE=""
OUTPUT=""
MODE=""
while (($#)); do
    case "$1" in
        --verify-sdk) MODE="verify-sdk" ;;
        --runtime-zip) MODE="runtime-zip" ;;
        --preset) shift; PRESET="${1:?--preset requires a value}" ;;
        --stage) shift; STAGE="${1:?--stage requires a value}" ;;
        --output) shift; OUTPUT="${1:?--output requires a value}" ;;
        *) echo "package.sh: unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done

[[ -n "$MODE" ]] || {
    echo "package.sh: --verify-sdk or --runtime-zip is required" >&2
    exit 2
}
case "$PRESET" in
    ci-release|ci-sanitize) ;;
    *) echo "package.sh: unknown preset: $PRESET" >&2; exit 2 ;;
esac

BUILD="$ROOT/build/$PRESET"
[[ -f "$BUILD/build.ninja" ]] || {
    echo "package.sh: $BUILD is not configured; run scripts/build.sh --preset $PRESET first" >&2
    echo "package.sh: packaging never starts a build itself" >&2
    exit 1
}

TMP=""
cleanup() { [[ -n "$TMP" ]] && rm -rf "$TMP"; }
trap cleanup EXIT
fresh_dir() {
    if [[ -n "$STAGE" ]]; then
        mkdir -p "$STAGE"
        printf '%s/%s' "$STAGE" "$1"
    else
        TMP=$(mktemp -d)
        printf '%s/%s' "$TMP" "$1"
    fi
}

# --- --verify-sdk: the installed SDK subgate ---------------------------------
if [[ "$MODE" == "verify-sdk" ]]; then
    PREFIX=$(fresh_dir "prefix")
    mkdir -p "$PREFIX"
    PREFIX="$PREFIX/usr"

    cmake --install "$BUILD" --prefix "$PREFIX"

    MAJOR=0
    LIB="$PREFIX/lib/libfluido.so.$MAJOR.1.0"
    [[ -f "$LIB" ]] || { echo "package.sh: $LIB missing from the install" >&2; exit 1; }
    for link in libfluido.so libfluido.so.$MAJOR; do
        [[ -e "$PREFIX/lib/$link" ]] || { echo "package.sh: symlink $link missing" >&2; exit 1; }
    done
    # Every public header of the installed SDK must be present.
    INSTALLED_HEADERS=$(cd "$PREFIX/include/fluido" && find . -type f -name '*.hpp' | sort)
    SOURCE_HEADERS=$(cd "$ROOT/include/fluido" && find . -type f -name '*.hpp' | sort)
    [[ "$INSTALLED_HEADERS" == "$SOURCE_HEADERS" ]] || {
        echo "package.sh: the installed headers differ from the source set" >&2
        diff <(echo "$SOURCE_HEADERS") <(echo "$INSTALLED_HEADERS") >&2 || true
        exit 1
    }
    [[ -f "$PREFIX/lib/cmake/Fluido/fluido-config.cmake" ]] || {
        echo "package.sh: package config missing" >&2; exit 1; }
    echo "staged install verified (libfluido.so.$MAJOR.1.0, $(echo "$INSTALLED_HEADERS" | wc -l) headers, cmake config)"

    # Independent consumer build against the staged prefix: only the
    # prefix is visible - no build tree, no source checkout includes.
    WORK=$(fresh_dir "consumer")
    mkdir -p "$WORK"
    CONSUMER_SRC="$ROOT/tests/consumer"
    cmake -S "$CONSUMER_SRC" -B "$WORK" -GNinja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$PREFIX" >"$WORK/configure.log" 2>&1 || {
            echo "package.sh: consumer configure failed; log follows" >&2
            cat "$WORK/configure.log" >&2
            exit 1
        }
    cmake --build "$WORK" >"$WORK/build.log" 2>&1 || {
        echo "package.sh: consumer build failed; log follows" >&2
        cat "$WORK/build.log" >&2
        exit 1
    }
    "$WORK/consumer" || { echo "package.sh: consumer run failed" >&2; exit 1; }
    echo "installed SDK consumer built, linked and ran against $PREFIX"
    exit 0
fi

# --- --runtime-zip: the ready-to-run testing package --------------------------
have() { command -v "$1" >/dev/null 2>&1; }
have zip || { echo "package.sh: the zip tool is required (--runtime-zip)" >&2; exit 1; }
have unzip || { echo "package.sh: the unzip tool is required (--runtime-zip)" >&2; exit 1; }

PACKAGE_NAME="fluido-linux-x86_64"
STAGE_ROOT=$(fresh_dir "$PACKAGE_NAME")
mkdir -p "$STAGE_ROOT"
ZIP_PATH="${OUTPUT:-$ROOT/build/package/fluido-linux-x86_64.zip}"
mkdir -p "$(dirname "$ZIP_PATH")"

TESTS_BUILD="$BUILD/tests"
APPS_BUILD="$BUILD/apps"

# The shipped test executables (the runnable suite of the package).
TEST_BINARIES=(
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
    graphics_render_tests
    material_render_tests
    text_tests
    text_buffer_tests
    text_render_tests
    ui_view_tests
    ui_layout_tests
    accessibility_semantics_tests
    runtime_tests
    headless_render_tests
    editing_integration_tests
    embedding_tests
    native_wayland_tests
    fluido_atspi_provider
    fluido_capture
    dmabuf_interop
)

for dir in bin lib tests assets/snapshots LICENSE; do
    mkdir -p "$STAGE_ROOT/$dir"
done

# bin: the demonstration and diagnostics applications.
for binary in fluido-demo fluido-diagnostics; do
    [[ -x "$APPS_BUILD/$binary" ]] || {
        echo "package.sh: $APPS_BUILD/$binary is missing (build first)" >&2
        exit 1
    }
    cp "$APPS_BUILD/$binary" "$STAGE_ROOT/bin/$binary"
done

# lib: the shared library with its versioned links (installed layout,
# library files only - the runtime package ships no headers or CMake
# package).
INSTALL_PREFIX=$(fresh_dir "install")
mkdir -p "$INSTALL_PREFIX"
cmake --install "$BUILD" --prefix "$INSTALL_PREFIX" \
    > "$INSTALL_PREFIX/install.log" 2>&1
# The install prefix carries the library directly under lib/ (the
# relative GNUInstallDirs layout; the ZIP's own root is the prefix).
for entry in "$INSTALL_PREFIX"/lib/libfluido.so*; do
    cp -a "$entry" "$STAGE_ROOT/lib/"
done

# tests: the runnable suite plus the independent AT-SPI client.
for binary in "${TEST_BINARIES[@]}"; do
    [[ -x "$TESTS_BUILD/$binary" ]] || {
        echo "package.sh: test executable $binary missing from the build" >&2
        exit 1
    }
    cp "$TESTS_BUILD/$binary" "$STAGE_ROOT/tests/$binary"
done
cp "$ROOT/tests/platform/atspi_client.py" "$STAGE_ROOT/tests/atspi_client.py"

# assets: the reference snapshot gallery of this build when the capture
# pipeline ran; an explicit note when it did not.
GALLERY="$ROOT/build/test-artifacts/gallery"
if [[ -f "$GALLERY/manifest.txt" ]]; then
    cp "$GALLERY/manifest.txt" "$STAGE_ROOT/assets/snapshots/"
    for category in offscreen native embedding; do
        [[ -d "$GALLERY/$category" ]] || continue
        mkdir -p "$STAGE_ROOT/assets/snapshots/$category"
        cp "$GALLERY/$category"/*.png "$STAGE_ROOT/assets/snapshots/$category/" 2>/dev/null || true
    done
else
    cat > "$STAGE_ROOT/assets/snapshots/README.txt" << 'NOTE'
No reference snapshot gallery was staged with this package. The gallery
is generated by scripts/capture.sh of the validation pipeline and
archived with each validation run; run.sh regenerates the offscreen
captures on this machine (captures-run/).
NOTE
fi

# The license and attribution payload of the distribution.
cp "$ROOT/LICENSE.txt" "$STAGE_ROOT/LICENSE.txt"
cp -a "$ROOT/LICENSE" "$STAGE_ROOT/"
cp "$ROOT/NOTICE" "$STAGE_ROOT/NOTICE"
cp "$ROOT/packaging/README.txt" "$STAGE_ROOT/README.txt"
cp "$ROOT/packaging/run.sh" "$STAGE_ROOT/run.sh"
chmod 755 "$STAGE_ROOT/run.sh"

# BUILD.txt: the exact tested source commit and toolchain.
COMMIT=$(git -c safe.directory="$ROOT" -C "$ROOT" rev-parse HEAD \
    2>/dev/null || echo "unknown")
DAWN_PIN=$(grep -o 'set(FLUIDO_DAWN_TAG "[^"]*")' "$ROOT/cmake/dependencies.cmake" \
    | sed 's/.*"\(.*\)".*/\1/')
{
    echo "Fluido testing package build record"
    echo "package: fluido-linux-x86_64"
    echo "source commit: $COMMIT"
    echo "built (UTC): $(date -u +"%Y-%m-%dT%H:%M:%SZ")"
    echo "build preset: $PRESET"
    echo "compiler: $(g++ --version | head -1)"
    echo "cmake: $(cmake --version | head -1)"
    echo "ninja: $(ninja --version)"
    echo "dawn pin: $DAWN_PIN"
    echo "target: Debian 13 (trixie) x86-64 compatible Linux"
} > "$STAGE_ROOT/BUILD.txt"

# No build-tree path may leak into the shipped binaries (no RPATH).
while IFS= read -r binary; do
    if readelf -d "$binary" 2>/dev/null | grep -q "$ROOT/build"; then
        echo "package.sh: $binary carries a build-tree RUNPATH" >&2
        exit 1
    fi
done < <(find "$STAGE_ROOT" -type f -perm -u+x)

echo "== staged package: $STAGE_ROOT =="
du -sh "$STAGE_ROOT"

# --- The clean-directory verification -----------------------------------------
# Extract the finished ZIP into a fresh directory and execute its
# run.sh: the package must work with relative library resolution only,
# without a rebuild, without the source tree and without development
# tooling beyond the documented runtime prerequisites.
ZIP_PATH=$(readlink -f -- "$ZIP_PATH" 2>/dev/null || echo "$ZIP_PATH")
rm -f "$ZIP_PATH"
( cd "$(dirname "$STAGE_ROOT")" && zip -r -y -q "$ZIP_PATH" "$PACKAGE_NAME" )
echo "== package written: $ZIP_PATH ($(du -h "$ZIP_PATH" | cut -f1)) =="

VERIFY_ROOT=$(fresh_dir "verify")
mkdir -p "$VERIFY_ROOT"
unzip -q "$ZIP_PATH" -d "$VERIFY_ROOT"
echo "== verifying the extracted package in $VERIFY_ROOT =="
"$VERIFY_ROOT/$PACKAGE_NAME/run.sh" | tee "$VERIFY_ROOT/run.log"
RUN_RC=${PIPESTATUS[0]}
if ((RUN_RC != 0)); then
    echo "package.sh: the extracted package failed its own run.sh (exit $RUN_RC)" >&2
    exit "$RUN_RC"
fi
echo "== the extracted package runs without rebuilding =="
exit 0
