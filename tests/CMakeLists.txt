# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE for details.

# Fluido test suite. Phase 1 scope: focused foundation tests, header
# isolation compilation of every public header, the shared-library export
# contract and the installed-consumer check (driven by
# scripts/package.sh, which runs tests/consumer against a staged install).

# --- Foundation unit tests ---------------------------------------------------
set(FLUIDO_FOUNDATION_TESTS
    foundation/color_tests
    foundation/error_tests
    foundation/geometry_tests
    foundation/identity_tests
    foundation/time_tests
    foundation/transform_tests)

foreach(test IN LISTS FLUIDO_FOUNDATION_TESTS)
    add_executable(${test} ${test}.cpp)
    target_link_libraries(${test} PRIVATE fluido)
    target_include_directories(${test} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
       CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${test} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# Version constants must match the CMake project version.
add_executable(foundation_version_tests foundation/version_tests.cpp)
target_link_libraries(foundation_version_tests PRIVATE fluido)
target_compile_definitions(foundation_version_tests PRIVATE
    FLUIDO_PROJECT_VERSION="${PROJECT_VERSION}")
add_test(NAME foundation_version_tests COMMAND foundation_version_tests)

# --- Header isolation: every public header compiles as the first include ----
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/header_isolation")
set(FLUIDO_PUBLIC_HEADERS
    fluido.hpp version.hpp
    foundation/color.hpp foundation/error.hpp foundation/geometry.hpp
    foundation/identity.hpp foundation/time.hpp foundation/transform.hpp)
set(FLUIDO_ISOLATION_SOURCES "")
foreach(header IN LISTS FLUIDO_PUBLIC_HEADERS)
    string(REGEX REPLACE "[/\\.]" "_" stem "${header}")
    set(unit "${CMAKE_CURRENT_BINARY_DIR}/header_isolation/${stem}.cpp")
    file(WRITE "${unit}" "#include <fluido/${header}>\n")
    list(APPEND FLUIDO_ISOLATION_SOURCES "${unit}")
endforeach()
add_library(fluido_header_isolation OBJECT ${FLUIDO_ISOLATION_SOURCES})
target_compile_features(fluido_header_isolation PUBLIC cxx_std_23)
target_include_directories(fluido_header_isolation
    PRIVATE ${PROJECT_SOURCE_DIR}/include)

# --- Shared-library export contract ------------------------------------------
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(
    NAME foundation_exports
    COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/foundation/exports_check.py"
            $<TARGET_FILE:fluido>)
