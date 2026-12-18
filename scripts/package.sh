#!/usr/bin/env bash
# Installs Fluido into a staging directory, verifies an installed consumer
# can build and link against the package, and assembles the distributable
# archive with checksums. No publication happens here.
#
--debug] [--stage DIR]|--debug] [--stage DIR]
set -Eeuo pipefail

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)
PRESET="release"
STAGE=""
while (($#)); do
    case "$1" in
        --release) PRESET="release" ;;
        --debug) PRESET="debug" ;;
        --foundation)
            PRESET="foundation"
            ;;
        --stage) shift; STAGE="$1" ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
    shift
done
STAGE="${STAGE:-$ROOT/build/$PRESET/package}"

BUILD="$ROOT/build/$PRESET"
mkdir -p "$STAGE"

# The package is built from a real build tree; build it if it is missing
# (incremental and cached through the dependency cache when it exists).
if [[ ! -f "$BUILD/build.ninja" && ! -f "$BUILD/CMakeCache.txt" ]]; then
    "$SCRIPT_DIR/build.sh" --"$PRESET"
fi

# No --config here: the generator is single-config, and a non-standard
# config name would filter out the per-config import files of the export.
cmake --install "$BUILD" --prefix "$STAGE/usr"
[[ -f "$STAGE/usr/lib/libfluido.a" || -f "$STAGE/usr/lib/fluido.lib" ]] \
    || { echo "package.sh: the static library was not installed" >&2; exit 1; }

# Consumer check: compile and link a real program against the installed
# package through its public headers only.
CHECKDIR=$(mktemp -d)
trap 'rm -rf "$CHECKDIR"' EXIT
cat > "$CHECKDIR/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.25)
project(consumer CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(Fluido CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE fluido::fluido)
EOF
# Consumer check: compile and link a real program against the installed
# package through its public headers only. With the text stack the program
# lays out widgets and shapes text, so the whole linked dependency chain is
# exercised; the foundation configuration checks the core API.
if [[ -f "$STAGE/usr/lib/cmake/Fluido/fluido-deps.cmake" ]]; then
    cat > "$CHECKDIR/main.cpp" <<'EOF'
#include <fluido/fluido.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/button.hpp>
#include <fluido/widgets/slider.hpp>

int main() {
    using namespace fluido;
    Context ctx;
    float value = 0.4f;
    Vec2 used;
    for (int i = 0; i < 5; ++i) {
        ctx.begin_frame(vec2(800.0f, 600.0f), 1.0f, i / 60.0, {});
        Ui ui(
            ctx, 0, Id::make("root"),
            Rect::from_min_size(Vec2::ZERO(), vec2(800.0f, 600.0f)));
        Button button("Ok");
        (void)ui.add(button);
        Slider slider(&value, 0.0f, 1.0f);
        (void)ui.add(slider);
        used = ui.used().size();
        ctx.end_frame();
    }
    const Vec2 label = ctx.measure("Fluido", 14.0f, Weight::Regular);
    return (used.x > 1.0f && used.y > 1.0f && label.x > 1.0f) ? 0 : 1;
}
EOF
else
    cat > "$CHECKDIR/main.cpp" <<'EOF'
#include <fluido/fluido.hpp>
int main() { return fluido::Color::BLUE().r > 0.0f ? 0 : 1; }
EOF
fi
# The consumer uses a standard build configuration; the preset name of the
# Fluido build itself (foundation) is not a configuration type.
CONSUMER_CONFIG="Release"
cmake -S "$CHECKDIR" -B "$CHECKDIR/build" -G Ninja -DCMAKE_PREFIX_PATH="$STAGE/usr" \
    -DCMAKE_BUILD_TYPE="$CONSUMER_CONFIG" >/dev/null
cmake --build "$CHECKDIR/build" >/dev/null
"$CHECKDIR/build/consumer"
echo "installed consumer compiled, linked and ran"

# Archive with metadata and checksums.
GIT_SHA=$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo "unknown")
OS=$(uname -s | tr '[:upper:]' '[:lower:]')
ARCH=$(uname -m)
NAME="fluido-$GIT_SHA-$OS-$ARCH-$PRESET"
tar -C "$STAGE" -czf "$STAGE/$NAME.tar.gz" usr
(cd "$STAGE" && sha256sum "$NAME.tar.gz" > "$NAME.tar.gz.sha256")
echo "package: $STAGE/$NAME.tar.gz"
