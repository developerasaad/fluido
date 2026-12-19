# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Fluido: native retained-mode UI framework for the Linux desktop.
# Development branch: next (the historical immediate-mode port is preserved
# unchanged on main). The build currently implements the foundation domain;
# later phases add graphics, text, ui, platform and application domains to
# this project exactly as their implementation lands.

cmake_minimum_required(VERSION 3.25)

project(
    fluido
    VERSION 0.1.0
    DESCRIPTION "Native retained-mode UI framework for the Linux desktop"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)

option(FLUIDO_BUILD_TESTS "Build the test suite" ON)
option(FLUIDO_SANITIZE
       "Comma-separated sanitizer list (address,undefined,...); empty = off" "")

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules.cmake)

if(FLUIDO_SANITIZE)
    # Applied to every target of this project (library, domains, tests) so
    # instrumented code and instrumented tests stay consistent. CI only.
    add_compile_options(-fsanitize=${FLUIDO_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${FLUIDO_SANITIZE})
endif()

# ---------------------------------------------------------------------------
# Private domain modules (ARCHITECTURE.txt section 2). Each domain gains its
# entry here when its implementation lands; foundation alone is real today.
# ---------------------------------------------------------------------------
fluido_add_domain_module(
    foundation
    SOURCES
        src/foundation/geometry.cpp
        src/foundation/transform.cpp
        src/foundation/color.cpp)

get_property(FLUIDO_MODULES GLOBAL PROPERTY FLUIDO_DOMAIN_MODULES)

# ---------------------------------------------------------------------------
# The shared library
# ---------------------------------------------------------------------------
add_library(fluido SHARED)
add_library(fluido::fluido ALIAS fluido)
foreach(module IN LISTS FLUIDO_MODULES)
    target_link_libraries(fluido PRIVATE fluido_${module})
endforeach()

target_compile_features(fluido PUBLIC cxx_std_23)
target_include_directories(
    fluido
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
           $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

set_target_properties(fluido PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(FLUIDO_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Install and export: one shared library, versioned SONAME, public headers
# and the CMake package. Full package closure is a Phase 8 gate; this
# install layout is validated per phase by the installed-consumer check.
# ---------------------------------------------------------------------------
include(CMakePackageConfigHelpers)

install(
    TARGETS fluido
    EXPORT fluido-targets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

install(DIRECTORY include/fluido/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/fluido)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/fluido-config-version.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/FluidoConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/fluido-config.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Fluido)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/fluido-config.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/fluido-config-version.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Fluido)

install(
    EXPORT fluido-targets
    NAMESPACE fluido::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Fluido)
