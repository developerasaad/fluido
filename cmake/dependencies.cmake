# Pinned dependencies of Fluido.
#
# One reproducible resolution path per dependency, no floating branches. CI
# caches the build directories against these revisions.

# --- Pins (single source of truth for scripts/dependencies.sh as well) ------
set(FLUIDO_SDL_VERSION "release-3.4.22")
set(FLUIDO_SDL_URL
    "https://github.com/libsdl-org/SDL/archive/refs/tags/${FLUIDO_SDL_VERSION}.tar.gz")
set(FLUIDO_FREETYPE_VERSION "VER-2-15-0")
set(FLUIDO_FREETYPE_URL
    "https://github.com/freetype/freetype/archive/refs/tags/${FLUIDO_FREETYPE_VERSION}.tar.gz")
set(FLUIDO_HARFBUZZ_VERSION "15.2.0")
set(FLUIDO_HARFBUZZ_URL
    "https://github.com/harfbuzz/harfbuzz/archive/refs/tags/${FLUIDO_HARFBUZZ_VERSION}.tar.gz")
set(FLUIDO_DAWN_URL "https://dawn.googlesource.com/dawn.git")
set(FLUIDO_DAWN_TAG "94b908eb8ace645d6589704360824206c007b98c")

include(FetchContent)

# --- Text stack: FreeType + HarfBuzz + ICU ----------------------------------
if(FLUIDO_WITH_TEXT)
    set(FT_DISABLE_ZLIB ON CACHE INTERNAL "")
    set(FT_DISABLE_BZIP2 ON CACHE INTERNAL "")
    set(FT_DISABLE_PNG ON CACHE INTERNAL "")
    set(FT_DISABLE_HARFBUZZ ON CACHE INTERNAL "")
    set(FT_DISABLE_BROTLI ON CACHE INTERNAL "")
    set(SKIP_INSTALL_ALL
        TRUE
        CACHE INTERNAL "" FORCE)
    FetchContent_Declare(
        freetype
        URL ${FLUIDO_FREETYPE_URL}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(freetype)

    set(HB_BUILD_SUBSETS
        FALSE
        CACHE INTERNAL "")
    set(HB_BUILD_TESTS
        FALSE
        CACHE INTERNAL "")
    set(HB_BUILD_UTILS
        FALSE
        CACHE INTERNAL "")
    set(HB_HAVE_FREETYPE
        TRUE
        CACHE INTERNAL "")
    set(HB_HAVE_GLIB
        FALSE
        CACHE INTERNAL "")
    set(HB_HAVE_ICU
        FALSE
        CACHE INTERNAL "")
    set(freetype2_DIR
        ${freetype_BINARY_DIR}
        CACHE INTERNAL "")
    FetchContent_Declare(
        harfbuzz
        URL ${FLUIDO_HARFBUZZ_URL}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(harfbuzz)

    # ICU: system package on Linux, brew on macOS, the one in the Windows
    # SDK. The library uses only the stable C API (ubrk, ubidi). Homebrew's
    # icu4c is keg-only, so its prefix is searched explicitly.
    set(FLUIDO_ICU_HINTS "")
    if(APPLE)
        execute_process(
            COMMAND brew --prefix icu4c
            OUTPUT_VARIABLE FLUIDO_ICU_BREW
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
            RESULT_VARIABLE FLUIDO_ICU_BREW_OK)
        if(FLUIDO_ICU_BREW_OK EQUAL 0)
            list(APPEND FLUIDO_ICU_HINTS ${FLUIDO_ICU_BREW})
        endif()
        list(APPEND FLUIDO_ICU_HINTS /opt/homebrew/opt/icu4c /usr/local/opt/icu4c)
    endif()
    find_path(
        FLUIDO_ICU_INCLUDE_DIR
        NAMES unicode/utypes.h
        HINTS ${FLUIDO_ICU_HINTS}
        PATH_SUFFIXES include)
    if(NOT FLUIDO_ICU_INCLUDE_DIR)
        # Windows SDK layout: icu.h next to the import library.
        find_path(FLUIDO_ICU_INCLUDE_DIR NAMES icu.h HINTS ${FLUIDO_ICU_HINTS})
    endif()
    find_library(
        FLUIDO_ICU_LIBRARY
        NAMES icuuc libicuuc
        HINTS ${FLUIDO_ICU_HINTS}
        PATH_SUFFIXES lib lib/x64)
    if(NOT FLUIDO_ICU_LIBRARY AND WIN32)
        find_library(FLUIDO_ICU_LIBRARY NAMES icu PATH_SUFFIXES lib/x64 lib)
    endif()
    if(NOT FLUIDO_ICU_INCLUDE_DIR OR NOT FLUIDO_ICU_LIBRARY)
        message(
            FATAL_ERROR
                "ICU (libicu-dev / brew icu4c / Windows SDK) is required; looked under '${FLUIDO_ICU_HINTS}'"
        )
    endif()
    message(STATUS "Fluido ICU: ${FLUIDO_ICU_LIBRARY} (${FLUIDO_ICU_INCLUDE_DIR})")

    # Platform font discovery: fontconfig on Linux, CoreText on macOS,
    # DirectWrite on Windows. System libraries, resolved again by the
    # package config on the consumer side.
    set(FLUIDO_FONT_LIBS "")
    set(FLUIDO_FONT_LIBS_INSTALL "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(FLUIDO_FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
        list(APPEND FLUIDO_FONT_LIBS $<BUILD_INTERFACE:PkgConfig::FLUIDO_FONTCONFIG>)
        list(APPEND FLUIDO_FONT_LIBS_INSTALL fontconfig)
    elseif(APPLE)
        find_library(FLUIDO_CORETEXT_LIBRARY CoreText REQUIRED)
        find_library(FLUIDO_COREFOUNDATION_LIBRARY CoreFoundation REQUIRED)
        list(APPEND FLUIDO_FONT_LIBS $<BUILD_INTERFACE:${FLUIDO_CORETEXT_LIBRARY}>)
        list(APPEND FLUIDO_FONT_LIBS $<BUILD_INTERFACE:${FLUIDO_COREFOUNDATION_LIBRARY}>)
        list(APPEND FLUIDO_FONT_LIBS_INSTALL "-framework CoreText" "-framework CoreFoundation")
    elseif(WIN32)
        list(APPEND FLUIDO_FONT_LIBS $<BUILD_INTERFACE:dwrite>)
        list(APPEND FLUIDO_FONT_LIBS_INSTALL dwrite)
    endif()
endif()

# --- GPU: Dawn ---------------------------------------------------------------
if(FLUIDO_WITH_GPU)
    set(DAWN_FETCH_DEPENDENCIES ON CACHE INTERNAL "")
    set(DAWN_ENABLE_VULKAN ON CACHE INTERNAL "")
    if(WIN32)
        set(DAWN_ENABLE_D3D12 ON CACHE INTERNAL "")
        set(DAWN_ENABLE_METAL OFF CACHE INTERNAL "")
    elseif(APPLE)
        set(DAWN_ENABLE_D3D12 OFF CACHE INTERNAL "")
        set(DAWN_ENABLE_METAL ON CACHE INTERNAL "")
    else()
        set(DAWN_ENABLE_D3D12 OFF CACHE INTERNAL "")
        set(DAWN_ENABLE_METAL OFF CACHE INTERNAL "")
    endif()
    set(DAWN_ENABLE_NULL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_OPENGL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_OPENGLES OFF CACHE INTERNAL "")
    set(DAWN_BUILD_SAMPLES OFF CACHE INTERNAL "")
    set(DAWN_BUILD_TESTS OFF CACHE INTERNAL "")
    # Dawn's GLFW windowing utilities are not used: the SDL3 host supplies
    # the native window handle to the surface. Building Dawn's bundled GLFW
    # would otherwise require the RandR development headers on Linux for a
    # library Fluido never links.
    set(DAWN_USE_GLFW OFF CACHE INTERNAL "")
    set(TINT_BUILD_TESTS OFF CACHE INTERNAL "")
    set(TINT_BUILD_CMD_TOOLS OFF CACHE INTERNAL "")
    set(TINT_BUILD_IR_BINARY OFF CACHE INTERNAL "")
    set(TINT_BUILD_SPV_READER OFF CACHE INTERNAL "")
    # Dawn's C++20 module interface cannot be built with GCC: CMake has no
    # way to discover GCC's module import graph, which fails the generate
    # step. Fluido consumes the plain headers, so the module interface is
    # turned off on every platform.
    set(DAWN_SUPPORTS_CXX_MODULES OFF CACHE INTERNAL "Dawn C++20 module support" FORCE)
    FetchContent_Declare(
        dawn
        GIT_REPOSITORY ${FLUIDO_DAWN_URL}
        GIT_TAG ${FLUIDO_DAWN_TAG}
        GIT_SHALLOW FALSE
        # Dawn fetches its dependencies itself through DAWN_FETCH_DEPENDENCIES
        # above. The git submodules are not cloned: they include ANGLE's
        # conformance suite, which lives in a private Google repository that
        # no public build can fetch.
        GIT_SUBMODULES "")
    FetchContent_MakeAvailable(dawn)
endif()

# --- Host: SDL3 ---------------------------------------------------------------
if(FLUIDO_WITH_HOST)
    set(SDL_SHARED OFF CACHE INTERNAL "")
    set(SDL_STATIC ON CACHE INTERNAL "")
    set(SDL_TEST_LIBRARY OFF CACHE INTERNAL "")
    set(SDL_INSTALL OFF CACHE INTERNAL "")
    FetchContent_Declare(
        sdl3
        URL ${FLUIDO_SDL_URL}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(sdl3)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # The Linux accessibility adapter speaks the AT-SPI D-Bus protocol as
        # a GDBus client: it discovers the accessibility bus through
        # org.a11y.Bus on the session bus and registers the AT-SPI interfaces
        # itself, so only GLib's gio is linked.
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(FLUIDO_GIO REQUIRED IMPORTED_TARGET gio-2.0)
    endif()
endif()
