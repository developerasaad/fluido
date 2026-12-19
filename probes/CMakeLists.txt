# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Phase 0 feasibility probe project (IMPLEMENTATION.txt sections 6.3-6.4).
#
# Temporary, focused validation programs that test prerequisite APIs of
# the pinned dependency stack; not a parallel production engine. The
# production library build in the repository root shares the same pin
# source (cmake/dependencies.cmake), which is the single resolution
# source of the project (IMPLEMENTATION.txt section 4.1).
#
# Presets: ci-release builds every probe including the pinned Dawn
# build; ci-lean builds only the probes that do not need Dawn (Wayland
# presentation and the substrate-library proof), for jobs that must not
# pay the Dawn build.

cmake_minimum_required(VERSION 3.25)

project(
    fluido_phase0_probes
    VERSION 0.1.0
    DESCRIPTION "Phase 0 dependency and native-feasibility probes of Fluido"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FLUIDO_PROBE_WITH_DAWN "Build the Dawn-dependent probes" ON)

find_package(PkgConfig REQUIRED)

# The single pin source of the project: the root cmake/dependencies.cmake
# carries the Dawn pin; CI caches the dependency build keyed on its
# content hash.
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/dependencies.cmake)

if(DEFINED ENV{FLUIDO_DEP_CACHE} AND NOT DEFINED FETCHCONTENT_BASE_DIR)
    set(FETCHCONTENT_BASE_DIR "$ENV{FLUIDO_DEP_CACHE}/fetch" CACHE PATH
        "Where the fetched dependencies live")
endif()

# --- Wayland presentation + substrate proof (no Dawn) ----------------------
pkg_check_modules(PROBE_WAYLAND REQUIRED IMPORTED_TARGET wayland-client)

find_program(WAYLAND_SCANNER_EXECUTABLE NAMES wayland-scanner REQUIRED)
set(XDG_SHELL_XML "/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml")
if(NOT EXISTS "${XDG_SHELL_XML}")
    message(FATAL_ERROR "xdg-shell protocol XML not found at ${XDG_SHELL_XML}")
endif()

add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.c"
           "${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.h"
    COMMAND ${WAYLAND_SCANNER_EXECUTABLE} client-header ${XDG_SHELL_XML}
            ${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.h
    COMMAND ${WAYLAND_SCANNER_EXECUTABLE} private-code ${XDG_SHELL_XML}
            ${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.c
    DEPENDS ${XDG_SHELL_XML}
    VERBATIM)

add_library(xdg_shell_protocol STATIC ${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.c)
target_include_directories(xdg_shell_protocol PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(xdg_shell_protocol PUBLIC PkgConfig::PROBE_WAYLAND)

add_executable(wayland_present src/wayland_present.cpp)
target_link_libraries(wayland_present PRIVATE xdg_shell_protocol)

pkg_check_modules(PROBE_SUBSTRATE REQUIRED IMPORTED_TARGET freetype2 harfbuzz
    icu-uc fontconfig gio-2.0 wayland-client xkbcommon)
add_executable(text_stack_probe src/text_stack_probe.cpp)
target_link_libraries(text_stack_probe PRIVATE PkgConfig::PROBE_SUBSTRATE)

# --- Dawn-dependent probes --------------------------------------------------
if(FLUIDO_PROBE_WITH_DAWN)
    set(DAWN_FETCH_DEPENDENCIES ON CACHE INTERNAL "")
    set(DAWN_ENABLE_VULKAN ON CACHE INTERNAL "")
    set(DAWN_ENABLE_D3D12 OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_METAL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_NULL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_OPENGL OFF CACHE INTERNAL "")
    set(DAWN_ENABLE_OPENGLES OFF CACHE INTERNAL "")
    set(DAWN_BUILD_SAMPLES OFF CACHE INTERNAL "")
    set(DAWN_BUILD_TESTS OFF CACHE INTERNAL "")
    # Dawn's GLFW windowing utilities are not used by any probe; the
    # bundled GLFW would otherwise require RandR headers for a library
    # nothing links.
    set(DAWN_USE_GLFW OFF CACHE INTERNAL "")
    set(TINT_BUILD_TESTS OFF CACHE INTERNAL "")
    set(TINT_BUILD_CMD_TOOLS OFF CACHE INTERNAL "")
    set(TINT_BUILD_IR_BINARY OFF CACHE INTERNAL "")
    set(TINT_BUILD_SPV_READER OFF CACHE INTERNAL "")
    # GCC cannot build Dawn's C++20 module interface: CMake has no way to
    # discover GCC's module import graph. The probes consume the plain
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

    add_executable(dawn_vulkan_probe src/dawn_vulkan_probe.cpp)
    target_link_libraries(dawn_vulkan_probe PRIVATE dawn::webgpu_dawn)

    add_executable(same_device_embed src/same_device_embed.cpp)
    target_link_libraries(same_device_embed PRIVATE dawn::webgpu_dawn)

    # Independent producer/consumer interop: the producer side uses the
    # system Vulkan loader and GBM directly; the consumer side is Dawn.
    find_package(Vulkan REQUIRED)
    pkg_check_modules(PROBE_GBM REQUIRED IMPORTED_TARGET gbm)
    add_executable(dmabuf_interop src/dmabuf_interop.cpp)
    target_link_libraries(dmabuf_interop PRIVATE dawn::webgpu_dawn Vulkan::Vulkan PkgConfig::PROBE_GBM)
endif()

message(STATUS "Fluido Phase 0 probes configured")
