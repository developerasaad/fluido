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

# The Phase 5 editing model tests: real editing sequences over the
# TextBuffer (composition, undo/redo, navigation, protocol projections).
add_executable(text_buffer_tests text/text_buffer_tests.cpp)
target_link_libraries(text_buffer_tests PRIVATE fluido)
target_include_directories(text_buffer_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(text_buffer_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME text_buffer_tests COMMAND text_buffer_tests)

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

# --- Accessibility tests --------------------------------------------------------
# The semantic model: snapshot structure, stable identities, removal,
# delta computation and the typed action contracts.
add_executable(accessibility_semantics_tests accessibility/semantics_tests.cpp)
target_link_libraries(accessibility_semantics_tests PRIVATE fluido)
target_include_directories(accessibility_semantics_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/accessibility
    ${PROJECT_SOURCE_DIR}/src/ui)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(accessibility_semantics_tests PRIVATE
        -Wall -Wextra)
endif()
add_test(NAME accessibility_semantics_tests
    COMMAND accessibility_semantics_tests)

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

# The Phase 5 editing integration: the focused editing session over the
# real surface (keyboard fallback, host-services clipboard/IME contracts,
# semantic actions on the live tree).
add_executable(editing_integration_tests runtime/editing_tests.cpp)
target_link_libraries(editing_integration_tests PRIVATE fluido)
target_include_directories(editing_integration_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${PROJECT_SOURCE_DIR}/src/text
    ${PROJECT_SOURCE_DIR}/src/ui)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(editing_integration_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME editing_integration_tests COMMAND editing_integration_tests)

# --- Headless snapshot gallery (Phase 5 capture pipeline) -----------------------
# The deterministic capture harness: builds the demonstration scenes from
# public APIs, renders through the real headless host, writes PNG
# artifacts and validates them. Executed by scripts/capture.sh; the
# executable requires a working Vulkan adapter.
find_package(ZLIB REQUIRED)
add_executable(fluido_capture
    capture/png_writer.cpp
    capture/scenes.cpp
    capture/capture_harness.cpp)
target_link_libraries(fluido_capture PRIVATE fluido ZLIB::ZLIB)
target_include_directories(fluido_capture PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${CMAKE_CURRENT_SOURCE_DIR}/capture
    ${PROJECT_SOURCE_DIR}/src/text)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(fluido_capture PRIVATE -Wall -Wextra)
endif()

# --- Phase 6 native fixtures (the suite harnesses drive them) -------------
# The embedding fixture: the compositor-host role with the pinned Dawn C
# API; runs as an ordinary ctest (it needs the working Vulkan adapter
# like the other GPU fixtures). The capture pipeline additionally runs
# it with FLUIDO_EMBEDDING_CAPTURE to export the verified composited
# render as the trusted-backdrop gallery entry (png_writer shared with
# the capture harness).
add_executable(embedding_tests embedding/embedding_tests.cpp
                            capture/png_writer.cpp)
target_link_libraries(embedding_tests PRIVATE fluido dawn::webgpu_dawn
                                               ZLIB::ZLIB)
target_include_directories(embedding_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${CMAKE_CURRENT_SOURCE_DIR}/capture)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(embedding_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME embedding_tests COMMAND embedding_tests)

# The native Wayland integration fixture: the labwc harness of the
# wayland-native suite runs it (not an ordinary ctest; it needs the
# compositor socket). The fixture drives the compositor's own virtual
# input, input-method and output-management peers as a second native
# connection, so it compiles the generated test-only protocol bindings
# and links libwayland-client beside them (the consumer vendor seam the
# dependency checker records for this tree).
add_executable(native_wayland_tests
    platform/native_wayland_tests.cpp
    ${FLUIDO_WAYLAND_TEST_PROTOCOL_SOURCES})
target_link_libraries(native_wayland_tests
    PRIVATE fluido PkgConfig::FLUIDO_WAYLAND_STACK)
target_include_directories(native_wayland_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation
    ${FLUIDO_WAYLAND_PROTOCOL_INCLUDE_DIR})
add_dependencies(native_wayland_tests
    ${FLUIDO_WAYLAND_PROTOCOL_GENERATION})
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(native_wayland_tests PRIVATE -Wall -Wextra)
endif()

# The AT-SPI provider fixture: a real native Application serving its
# committed semantics through the platform's GDBus provider; the atspi
# suite harness runs it under the compositor and the isolated D-Bus
# session (not an ordinary ctest; the independent python client drives
# it from a separate process).
add_executable(fluido_atspi_provider platform/atspi_provider.cpp)
target_link_libraries(fluido_atspi_provider PRIVATE fluido)
target_include_directories(fluido_atspi_provider PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/foundation)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(fluido_atspi_provider PRIVATE -Wall -Wextra)
endif()

# The independent DMA-BUF interoperability fixture (IMPLEMENTATION.txt
# section 6.4 capability proof C, retained as the hardware-validation
# fixture of the testing package). The producer side uses the system
# Vulkan loader and GBM directly; the consumer side is the pinned Dawn
# C API. It runs through the hardware suite (scripts/test.sh --suite
# hardware), never as an ordinary ctest: exit 3 records the interop
# capability absent on this adapter (the software CI device), which is a
# pending hardware gate, not a test failure.
find_package(Vulkan REQUIRED)
pkg_check_modules(FLUIDO_TEST_GBM REQUIRED IMPORTED_TARGET gbm)
add_executable(dmabuf_interop hardware/dmabuf_interop.cpp)
target_link_libraries(dmabuf_interop
    PRIVATE fluido dawn::webgpu_dawn Vulkan::Vulkan
            PkgConfig::FLUIDO_TEST_GBM)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(dmabuf_interop PRIVATE -Wall -Wextra)
endif()

# --- Header isolation: every public header compiles as the first include ----
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/header_isolation")
set(FLUIDO_PUBLIC_HEADERS
    fluido.hpp version.hpp
    foundation/color.hpp foundation/error.hpp foundation/geometry.hpp
    foundation/identity.hpp foundation/time.hpp foundation/transform.hpp
    input/command.hpp input/event.hpp
    animation/animation.hpp animation/curve.hpp animation/spring.hpp
    text/font.hpp text/text_style.hpp text/text_layout.hpp
    text/text_system.hpp text/text_buffer.hpp
    accessibility/semantics.hpp
    appearance/appearance.hpp appearance/preferences.hpp
    graphics/image.hpp graphics/material.hpp graphics/painter.hpp
    graphics/path.hpp graphics/render_frame.hpp graphics/renderer.hpp
    graphics/shape.hpp
    ui/view.hpp ui/container.hpp ui/layout.hpp ui/event_context.hpp
    ui/stack.hpp ui/overlay.hpp ui/label.hpp ui/panel.hpp ui/divider.hpp
    runtime/runtime.hpp runtime/surface.hpp runtime/frame.hpp
    runtime/headless.hpp
    application/application.hpp application/window.hpp
    application/popup.hpp application/panel_surface.hpp
    embedding/dawn.hpp)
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
# The opt-in embedding header exposes the pinned WGPU types by design
# (its install travels through the separate fluido::dawn_embedding
# target): its isolation unit compiles with the matching Dawn headers,
# exactly like the embedding consumer target.
target_link_libraries(fluido_header_isolation PRIVATE dawn::webgpu_dawn)

# --- Shared-library export contract ------------------------------------------
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(
    NAME foundation_exports
    COMMAND Python3::Interpreter
            "${CMAKE_CURRENT_SOURCE_DIR}/foundation/exports_check.py"
            $<TARGET_FILE:fluido>)
