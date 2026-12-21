# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Fluido: native retained-mode UI framework for the Linux desktop.
# Development branch: next (the historical immediate-mode port is preserved
# unchanged on main). The build implements the foundation, input, text,
# graphics, appearance, ui and runtime domains; the platform and
# application domains land in their later phases.

cmake_minimum_required(VERSION 3.25)

project(
    fluido
    VERSION 0.1.0
    DESCRIPTION "Native retained-mode UI framework for the Linux desktop"
    LANGUAGES CXX)
# The generated Wayland protocol bindings are C sources compiled into the
# platform domain (wayland-scanner private-code output).
enable_language(C)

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

# The fetched Dawn objects must link into the shared library: every
# subsequently defined target of this project (the domain modules, Dawn's
# included) is position independent.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Dawn Native, pinned in cmake/dependencies.cmake; the graphics domain
# compiles against its generated C API headers and the shared library
# links dawn::webgpu_dawn privately. The dependency cache location mirrors
# the probe project so CI caches one Dawn build per pin for both.
if(DEFINED ENV{FLUIDO_DEP_CACHE} AND NOT DEFINED FETCHCONTENT_BASE_DIR)
    set(FETCHCONTENT_BASE_DIR "$ENV{FLUIDO_DEP_CACHE}/fetch" CACHE PATH
        "Where the fetched dependencies live")
endif()
fluido_fetch_dawn()

if(FLUIDO_SANITIZE)
    # Applied to every target of this project (library, domains, tests) so
    # instrumented code and instrumented tests stay consistent. CI only.
    add_compile_options(-fsanitize=${FLUIDO_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${FLUIDO_SANITIZE})
endif()

# ---------------------------------------------------------------------------
# Private domain modules (ARCHITECTURE.txt section 2). Each domain gains its
# entry here when its implementation lands; foundation and graphics are real
# today.
# ---------------------------------------------------------------------------
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_shaders.cmake)
embed_fluido_shaders(
    SOURCES common shape composite blur glass luminance
    OUT FLUIDO_EMBEDDED_SHADERS)

fluido_add_domain_module(
    foundation
    SOURCES
        src/foundation/geometry.cpp
        src/foundation/transform.cpp
        src/foundation/color.cpp)

fluido_add_domain_module(
    animation
    SOURCES
        src/animation/spring.cpp
        src/animation/curve.cpp
        src/animation/animation.cpp
        src/animation/timeline.cpp
        src/animation/transaction.cpp
    DEPENDS_ON
        foundation)

fluido_add_domain_module(
    input
    SOURCES
        src/input/event.cpp
    DEPENDS_ON
        foundation)

fluido_add_domain_module(
    text
    SOURCES
        src/text/text_style.cpp
        src/text/unicode.cpp
        src/text/fontconfig_source.cpp
        src/text/font_face.cpp
        src/text/font_database.cpp
        src/text/shaper.cpp
        src/text/glyph_rasterizer.cpp
        src/text/text_layout.cpp
        src/text/text_buffer.cpp
        src/text/undo_history.cpp
        src/text/text_system.cpp
    DEPENDS_ON
        foundation)

# The substrate text stack (FreeType/HarfBuzz/ICU/Fontconfig) is private to
# the text domain: only its seam units include the C headers, and no public
# header mentions any of their types.
target_link_libraries(fluido_text PRIVATE PkgConfig::FLUIDO_TEXT_STACK)

fluido_add_domain_module(
    accessibility
    SOURCES
        src/accessibility/semantics.cpp
    DEPENDS_ON
        foundation)

fluido_add_domain_module(
    graphics
    SOURCES
        src/graphics/path.cpp
        src/graphics/path_geometry.cpp
        src/graphics/raster.cpp
        src/graphics/shape.cpp
        src/graphics/image.cpp
        src/graphics/material.cpp
        src/graphics/painter.cpp
        src/graphics/display_list.cpp
        src/graphics/damage_region.cpp
        src/graphics/scene.cpp
        src/graphics/render_plan.cpp
        src/graphics/render_frame.cpp
        src/graphics/renderer.cpp
        src/graphics/dawn/device.cpp
        src/graphics/dawn/pipelines.cpp
        src/graphics/dawn/texture_pool.cpp
        src/graphics/dawn/images.cpp
        src/graphics/dawn/target.cpp
        src/graphics/dawn/pass_encoder.cpp
        src/graphics/dawn/readback.cpp
        src/graphics/dawn/glyph_atlas.cpp
        src/graphics/dawn/surface_target.cpp
        src/graphics/dawn/shared_texture.cpp
        ${FLUIDO_EMBEDDED_SHADERS}
    DEPENDS_ON
        foundation
        text)

fluido_add_domain_module(
    appearance
    SOURCES
        src/appearance/appearance.cpp
        src/appearance/tokens.cpp
        src/appearance/material_recipes.cpp
    DEPENDS_ON
        foundation
        text
        graphics
        animation)

fluido_add_domain_module(
    ui
    SOURCES
        src/ui/view.cpp
        src/ui/container.cpp
        src/ui/layout.cpp
        src/ui/tree.cpp
        src/ui/input_router.cpp
        src/ui/focus_scope.cpp
        src/ui/view_scene.cpp
        src/ui/semantics_builder.cpp
        src/ui/stack.cpp
        src/ui/overlay.cpp
        src/ui/label.cpp
        src/ui/panel.cpp
        src/ui/divider.cpp
    DEPENDS_ON
        foundation
        input
        animation
        text
        accessibility
        graphics
        appearance)
        # The accessibility domain edge (ui -> accessibility) is the
        # semantic derivation seam of ARCHITECTURE.txt section 6.3.

fluido_add_domain_module(
    runtime
    SOURCES
        src/runtime/runtime.cpp
        src/runtime/surface.cpp
        src/runtime/frame.cpp
        src/runtime/editing_session.cpp
        src/runtime/headless_services.cpp
        src/runtime/headless.cpp
    DEPENDS_ON
        foundation
        input
        animation
        text
        accessibility
        graphics
        appearance
        ui)
        # The accessibility domain edge (runtime -> accessibility) carries
        # the host services' semantic publication contract.

# The graphics backend is the declared narrow vendor seam of
# ARCHITECTURE.txt section 2: only the private Dawn implementation units
# include the pinned C API headers and link the Dawn target.
target_link_libraries(fluido_graphics PRIVATE dawn::webgpu_dawn)
target_include_directories(fluido_graphics PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/shaders)

# ---------------------------------------------------------------------------
# The native Wayland host domain (Phase 6, ARCHITECTURE.txt section 9).
# The generated protocol bindings are private build inputs; the substrate
# stack (libwayland-client, xkbcommon, GIO/GDBus) resolves once through
# pkg-config exactly as the text stack does.
# ---------------------------------------------------------------------------
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/wayland_protocols.cmake)
fluido_generate_wayland_protocols(
    LIBRARY_PROTOCOLS
        xdg-shell viewporter presentation-time fractional-scale
        cursor-shape text-input xdg-decoration wlr-layer-shell
        tablet
    TEST_PROTOCOLS
        xdg-shell input-method wlr-virtual-pointer virtual-keyboard
        wlr-output-management
    OUT_SOURCES FLUIDO_WAYLAND_PROTOCOL_SOURCES
    OUT_TEST_SOURCES FLUIDO_WAYLAND_TEST_PROTOCOL_SOURCES
    OUT_INCLUDE_DIR FLUIDO_WAYLAND_PROTOCOL_INCLUDE_DIR
    OUT_GENERATION_TARGET FLUIDO_WAYLAND_PROTOCOL_GENERATION)

fluido_add_domain_module(
    linux
    SOURCES
        src/platform/linux/display.cpp
        src/platform/linux/event_loop.cpp
        src/platform/linux/glib_dispatch.cpp
        src/platform/linux/wayland_surface.cpp
        src/platform/linux/xdg_window.cpp
        src/platform/linux/xdg_popup.cpp
        src/platform/linux/layer_surface.cpp
        src/platform/linux/presentation.cpp
        src/platform/linux/seat.cpp
        src/platform/linux/keyboard.cpp
        src/platform/linux/clipboard.cpp
        src/platform/linux/drag_drop.cpp
        src/platform/linux/text_input.cpp
        src/platform/linux/preferences.cpp
        src/platform/linux/atspi/adapter.cpp
        src/platform/linux/atspi/object.cpp
        ${FLUIDO_WAYLAND_PROTOCOL_SOURCES}
    DEPENDS_ON
        foundation
        input
        animation
        text
        accessibility
        graphics
        appearance
        ui
        runtime)

target_link_libraries(fluido_linux PRIVATE PkgConfig::FLUIDO_WAYLAND_STACK)
target_include_directories(fluido_linux PRIVATE
    ${FLUIDO_WAYLAND_PROTOCOL_INCLUDE_DIR})
# The generated headers are compile inputs of every unit of the domain
# (display.hpp and its siblings include "<name>-protocol.h"); the
# generation target orders the scanner output before any of them.
add_dependencies(fluido_linux ${FLUIDO_WAYLAND_PROTOCOL_GENERATION})


# The AT-SPI adapter's embedded introspection joins the platform domain
# (the same deterministic embedded-asset step as the shaders).
embed_fluido_atspi_xml(OUT FLUIDO_ATSPI_INTERFACES_XML)
target_sources(fluido_linux PRIVATE ${FLUIDO_ATSPI_INTERFACES_XML})
target_include_directories(fluido_linux PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/atspi)

# ---------------------------------------------------------------------------
# The application domain (Phase 6, ARCHITECTURE.txt sections 5.2-5.3): the
# native composition over the linux host, installed as the ordinary public
# application API.
# ---------------------------------------------------------------------------
fluido_add_domain_module(
    application
    SOURCES
        src/application/application.cpp
        src/application/window.cpp
        src/application/popup.cpp
        src/application/panel_surface.cpp
    DEPENDS_ON
        foundation
        input
        animation
        text
        accessibility
        graphics
        appearance
        ui
        runtime
        linux)
target_include_directories(fluido_application PRIVATE
    ${PROJECT_SOURCE_DIR}/src/platform
    ${FLUIDO_WAYLAND_PROTOCOL_INCLUDE_DIR})
# The application units include the platform headers (impl.hpp reaches
# display.hpp and its siblings): the generated protocol headers resolve
# in the same private include dir the linux domain uses, and the
# generation target orders the scanner output before any of them
# compiles.
add_dependencies(fluido_application ${FLUIDO_WAYLAND_PROTOCOL_GENERATION})

# ---------------------------------------------------------------------------
# The opt-in embedding domain (ARCHITECTURE.txt sections 5.1 and 7.3): the
# pinned WGPU interface target for trusted compositor hosts. The ordinary
# consumer never links it; the installed fluido::dawn_embedding target
# (Phase 8 packaging) carries the matching Dawn headers and link closure.
# ---------------------------------------------------------------------------
fluido_add_domain_module(
    embedding
    SOURCES
        src/embedding/dawn.cpp
    DEPENDS_ON
        foundation
        graphics
        runtime)
target_link_libraries(fluido_embedding PRIVATE dawn::webgpu_dawn)
get_property(FLUIDO_MODULES GLOBAL PROPERTY FLUIDO_DOMAIN_MODULES)

# ---------------------------------------------------------------------------
# The shared library
# ---------------------------------------------------------------------------
add_library(fluido SHARED)
add_library(fluido::fluido ALIAS fluido)
foreach(module IN LISTS FLUIDO_MODULES)
    target_link_libraries(fluido PRIVATE fluido_${module})
endforeach()
# Dawn links privately into the shared library (the graphics domain's
# backend); the public headers carry no Dawn type.
target_link_libraries(fluido PRIVATE dawn::webgpu_dawn)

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
# The applications of the testing package (Phase 6): the native
# demonstration application and the hardware diagnostics tool, built from
# the same single release configuration every validation consumes.
# ---------------------------------------------------------------------------
add_subdirectory(apps)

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
