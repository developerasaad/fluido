# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Single dependency pin and resolution source of Fluido
# (IMPLEMENTATION.txt section 4.1). The Dawn Native pin serves the Phase 0
# feasibility probe fixtures AND the graphics domain of the library (which
# links it from Phase 2 on); this file is the single authoritative copy for
# every consumer. The probe project is never allowed to carry a second
# copy of the value.

# Dawn Native (BSD-3-Clause / Apache-2.0), fetched as source at configure
# time with the validated FetchContent option set of probes/CMakeLists.txt.
# Both consumers set position-independent code globally before including
# this file so the shared libfluido.so links the fetched static objects
# against a compatible build; the CI Dawn cache keys on this file's hash.
set(FLUIDO_DAWN_URL "https://dawn.googlesource.com/dawn.git")
set(FLUIDO_DAWN_TAG "94b908eb8ace645d6589704360824206c007b98c")

# Substrate text stack of Phase 4 (IMPLEMENTATION.txt 10.1): the Debian
# system packages of FreeType, HarfBuzz, ICU and Fontconfig, resolved once
# here for the text domain (the probes verify the same set for their own
# fixtures). One ABI variant per process; no second vendored copy.
find_package(PkgConfig REQUIRED)
pkg_check_modules(FLUIDO_TEXT_STACK REQUIRED IMPORTED_TARGET
    freetype2 harfbuzz icu-uc fontconfig)

# Native host substrate stack of Phase 6 (IMPLEMENTATION.txt 12.1): the
# system Wayland client, xkbcommon and GIO/GDBus libraries the
# platform/linux domain links (the same packages serve the native tests
# and the compositor fixture environment; the protocol XMLs come from the
# system wayland-protocols package plus the committed protocols/ inputs).
pkg_check_modules(FLUIDO_WAYLAND_STACK REQUIRED IMPORTED_TARGET
    wayland-client xkbcommon glib-2.0 gio-2.0)

# Dawn is a dependency of the library from Phase 2 on: the graphics domain
# owns it privately. The option set below is the validated one of the Phase
# 0 probes (GCC cannot build Dawn's C++20 module interface; no private
# Google submodules; only the Vulkan backend).
macro(fluido_fetch_dawn)
    set(DAWN_FETCH_DEPENDENCIES ON CACHE INTERNAL "")
    set(DAWN_ENABLE_VULKAN ON CACHE INTERNAL "")
    set(DAWN_ENABLE_D3D12 OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_METAL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_NULL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_OPENGL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_OPENGLES OFF CACHE INTERNAL "")
    set(DAWN_BUILD_SAMPLES OFF CACHE INTERNAL "")
    set(DAWN_BUILD_TESTS OFF CACHE INTERNAL "")
    # Dawn's GLFW windowing utilities are not used; the bundled GLFW would
    # otherwise require RandR headers for a library nothing links.
    set(DAWN_USE_GLFW OFF CACHE INTERNAL "")
    set(TINT_BUILD_TESTS OFF CACHE INTERNAL "")
    set(TINT_BUILD_CMD_TOOLS OFF CACHE INTERNAL "")
    set(TINT_BUILD_IR_BINARY OFF CACHE INTERNAL "")
    set(TINT_BUILD_SPV_READER OFF CACHE INTERNAL "")
    # GCC cannot build Dawn's C++20 module interface: CMake has no way to
    # discover GCC's module import graph. The consumers use the plain
    # generated headers.
    set(DAWN_SUPPORTS_CXX_MODULES OFF CACHE INTERNAL "" FORCE)
    include(FetchContent)
    FetchContent_Declare(
        dawn
        GIT_REPOSITORY ${FLUIDO_DAWN_URL}
        GIT_TAG ${FLUIDO_DAWN_TAG}
        GIT_SHALLOW FALSE
        # Dawn fetches its own public dependencies via
        # DAWN_FETCH_DEPENDENCIES; the git submodules (ANGLE's conformance
        # suite in a private Google repository) are deliberately not cloned.
        GIT_SUBMODULES "")
    FetchContent_MakeAvailable(dawn)
endmacro()
