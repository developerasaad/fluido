# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Fluido test suite. Phase 1-2 scope: focused foundation tests, the
# graphics suite (CPU-side display-list/damage/rasterizer/image tests and
# the GPU render fixture), header isolation compilation of every public
# header, the shared-library export contract and the installed-consumer
# check (driven by scripts/package.sh, which runs tests/consumer against a
# staged install).

# --- Foundation unit tests ---------------------------------------------------
set(FLUIDO_FOUNDATION_TESTS
    color
    error
    geometry
    identity
    time
    transform)

foreach(name IN LISTS FLUIDO_FOUNDATION_TESTS)
    set(test foundation_${name}_tests)
    add_executable(${test} foundation/${name}_tests.cpp)
    target_link_libraries(${test} PRIVATE fluido)
    target_include_directories(${test}
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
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

# --- Animation tests ------------------------------------------------------------
add_executable(animation_tests animation/animation_tests.cpp)
target_link_libraries(animation_tests PRIVATE fluido)
target_include_directories(animation_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(animation_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME animation_tests COMMAND animation_tests)

# --- Appearance tests ------------------------------------------------------------
add_executable(appearance_tests appearance/appearance_tests.cpp)
target_link_libraries(appearance_tests PRIVATE fluido)
target_include_directories(appearance_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(appearance_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME appearance_tests COMMAND appearance_tests)

# --- Graphics tests ------------------------------------------------------------
# CPU-side tests use the designated private seams of the graphics domain
# (ARCHITECTURE.txt: tests may depend on declared private seams); the GPU
# fixture drives the public API only.
set(FLUIDO_GRAPHICS_CPU_TESTS
    graphics_path
    graphics_raster
    graphics_painter
    graphics_damage
    graphics_image
    graphics_material)

function(fluido_graphics_cpu_test name)
    set(test ${name}_tests)
    add_executable(${test} graphics/${name}.cpp)
    target_link_libraries(${test} PRIVATE fluido)
    target_include_directories(${test} PRIVATE
        ${PROJECT_SOURCE_DIR}/src/graphics
        ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
       CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${test} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${test} COMMAND ${test})
endfunction()

foreach(name IN LISTS FLUIDO_GRAPHICS_CPU_TESTS)
    fluido_graphics_cpu_test(${name})
endforeach()

# The GPU render fixture: links the real library and requires a working
# Vulkan adapter (llvmpipe/lavapipe in CI); a missing device is a failure,
# never a silent skip.
add_executable(graphics_render_tests graphics/render_tests.cpp)
target_link_libraries(graphics_render_tests PRIVATE fluido)
target_include_directories(graphics_render_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(graphics_render_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME graphics_render_tests COMMAND graphics_render_tests)

# The GPU material laboratory (DESIGN.txt 13.1 subset of this phase): the
# same device requirement as graphics_render_tests.
add_executable(material_render_tests graphics/material_render_tests.cpp)
target_link_libraries(material_render_tests PRIVATE fluido)
target_include_directories(material_render_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(material_render_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME material_render_tests COMMAND material_render_tests)

# --- Text tests ------------------------------------------------------------
# CPU-side shaping/layout tests over the public TextSystem; the GPU fixture
# renders shaped glyphs through the glyph atlas and reads them back.
add_executable(text_tests text/text_tests.cpp)
target_link_libraries(text_tests PRIVATE fluido)
target_include_directories(text_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(text_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME text_tests COMMAND text_tests)

add_executable(text_render_tests text/text_render_tests.cpp)
target_link_libraries(text_render_tests PRIVATE fluido)
target_include_directories(text_render_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(text_render_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME text_render_tests COMMAND text_render_tests)

# --- UI tests ---------------------------------------------------------------
# Tree lifecycle, input routing and layout over the designated private ui
# seams (tree/router/focus) and the public views.
add_executable(ui_view_tests ui/view_tests.cpp)
target_link_libraries(ui_view_tests PRIVATE fluido)
target_include_directories(ui_view_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/ui)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(ui_view_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME ui_view_tests COMMAND ui_view_tests)

add_executable(ui_layout_tests ui/layout_tests.cpp)
target_link_libraries(ui_layout_tests PRIVATE fluido)
target_include_directories(ui_layout_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/ui
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(ui_layout_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME ui_layout_tests COMMAND ui_layout_tests)

# --- Runtime tests ------------------------------------------------------------
# The frame state machine and the headless end-to-end fixture exercise the
# real renderer (a working Vulkan adapter is required, llvmpipe in CI).
add_executable(runtime_tests runtime/runtime_tests.cpp)
target_link_libraries(runtime_tests PRIVATE fluido)
target_include_directories(runtime_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(runtime_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME runtime_tests COMMAND runtime_tests)

add_executable(headless_render_tests runtime/headless_render_tests.cpp)
target_link_libraries(headless_render_tests PRIVATE fluido)
target_include_directories(headless_render_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(headless_render_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME headless_render_tests COMMAND headless_render_tests)

# --- Header isolation: every public header compiles as the first include ----
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/header_isolation")
set(FLUIDO_PUBLIC_HEADERS
    fluido.hpp version.hpp
    foundation/color.hpp foundation/error.hpp foundation/geometry.hpp
    foundation/identity.hpp foundation/time.hpp foundation/transform.hpp
    input/command.hpp input/event.hpp
    animation/animation.hpp animation/curve.hpp animation/spring.hpp
    text/font.hpp text/text_style.hpp text/text_layout.hpp
    text/text_system.hpp
    appearance/appearance.hpp appearance/preferences.hpp
    graphics/image.hpp graphics/material.hpp graphics/painter.hpp
    graphics/path.hpp graphics/render_frame.hpp graphics/renderer.hpp
    graphics/shape.hpp
    ui/view.hpp ui/container.hpp ui/layout.hpp ui/event_context.hpp
    ui/stack.hpp ui/overlay.hpp ui/label.hpp ui/panel.hpp ui/divider.hpp
    runtime/runtime.hpp runtime/surface.hpp runtime/frame.hpp
    runtime/headless.hpp)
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
