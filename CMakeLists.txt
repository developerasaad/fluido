cmake_minimum_required(VERSION 3.25)

project(
    fluido
    VERSION 0.4.0
    DESCRIPTION "Native C++ UI toolkit with a custom GPU renderer and an immediate-mode API"
    LANGUAGES C CXX)

# Fluido is a static library. A shared build is not part of the contract.
set(BUILD_SHARED_LIBS OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(GNUInstallDirs)
include(CTest)

# Objective-C++ for the NSAccessibility adapter on macOS. Enabled at file
# scope, before any dependency is added: CMake loads the language rules once
# for the whole generate step, and a late enable_language after nested
# projects leaves them unset.
if(APPLE)
    enable_language(OBJCXX)
endif()

option(FLUIDO_BUILD_EXAMPLES "Build the showcase" OFF)
option(FLUIDO_BUILD_TESTS "Build the test suite" ON)
# Dependency blocks, turned on as the port of each area lands. All default
# ON; a partial checkout of the port can configure them OFF to iterate on the
# foundation alone. The final package requires all three.
option(FLUIDO_WITH_TEXT "Text engine (HarfBuzz, FreeType, ICU)" ON)
option(FLUIDO_WITH_GPU "Dawn renderer" ON)
option(FLUIDO_WITH_HOST "Native window host (SDL3, accessibility)" ON)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
# The shared dependency cache: FLUIDO_DEP_CACHE (exported by the scripts
# and the CI) moves every fetched source and dependency build under it, so
# they are reused between runs. CMake does not read this environment
# variable by itself; a plain local build without it keeps the default
# build-directory layout.
if(DEFINED ENV{FLUIDO_DEP_CACHE} AND NOT DEFINED FETCHCONTENT_BASE_DIR)
    set(FETCHCONTENT_BASE_DIR "$ENV{FLUIDO_DEP_CACHE}/fetch" CACHE PATH
        "Where the fetched dependencies live")
endif()
include(${CMAKE_CURRENT_LIST_DIR}/cmake/dependencies.cmake)

# ---------------------------------------------------------------------------
# Library
# ---------------------------------------------------------------------------
add_library(fluido STATIC)
add_library(fluido::fluido ALIAS fluido)

target_compile_features(fluido PUBLIC cxx_std_23)

target_include_directories(
    fluido
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
           $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

set(FLUIDO_SOURCES
    src/geometry.cpp
    src/color.cpp
    src/animation.cpp
    src/material.cpp
    src/input.cpp
    src/icon.cpp
    src/paint.cpp
    src/context.cpp
    src/ui.cpp
    # Pass planning, captures and damage tracking: pure CPU, no Dawn.
    src/rendering/gpu_planner.cpp)

target_sources(fluido PRIVATE ${FLUIDO_SOURCES})
target_include_directories(fluido PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(FLUIDO_WITH_TEXT)
    target_sources(
        fluido
        PRIVATE src/text_engine.cpp
                src/text/font_system.cpp
                src/text/font_files.cpp
                src/text/shape.cpp
                src/widgets/toast.cpp
                # Widgets lay out and draw text, so they are part of the text
                # stack.
                src/widgets/press.cpp
                src/widgets/thumb.cpp
                src/widgets/panel.cpp
                src/widgets/popup.cpp
                src/widgets/button.cpp
                src/widgets/controls.cpp
                src/widgets/progress.cpp
                src/widgets/slider.cpp
                src/widgets/list.cpp
                src/widgets/tab_bar.cpp
                src/widgets/color_picker.cpp
                src/widgets/menu.cpp
                src/widgets/text_edit.cpp)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(fluido PRIVATE src/text/font_system_linux.cpp)
    elseif(WIN32)
        target_sources(fluido PRIVATE src/text/font_system_windows.cpp)
    elseif(APPLE)
        target_sources(fluido PRIVATE src/text/font_system_macos.cpp)
    endif()
    # $<BUILD_INTERFACE:...> links the fetched targets while building, but
    # keeps their names out of the installed export: the package config
    # reconstructs the link line from the dependency archives it installs.
    target_link_libraries(
        fluido
        PRIVATE $<BUILD_INTERFACE:freetype>
                $<BUILD_INTERFACE:harfbuzz>
                $<BUILD_INTERFACE:${FLUIDO_ICU_LIBRARY}>
                ${FLUIDO_FONT_LIBS}
                "$<INSTALL_INTERFACE:>")
    target_include_directories(fluido SYSTEM PRIVATE ${FLUIDO_ICU_INCLUDE_DIR})
    target_compile_definitions(fluido PRIVATE FLUIDO_WITH_TEXT=1)
    # Ship the dependency archives so an installed consumer can link the
    # static library without building the stack itself.
    install(
        FILES $<TARGET_FILE:freetype> $<TARGET_FILE:harfbuzz>
        DESTINATION ${CMAKE_INSTALL_LIBDIR})
    file(
        GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/fluido-deps.cmake"
        CONTENT "set(FLUIDO_DEP_FREETYPE \"$<TARGET_FILE_NAME:freetype>\")
set(FLUIDO_DEP_HARFBUZZ \"$<TARGET_FILE_NAME:harfbuzz>\")
")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/fluido-deps.cmake"
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Fluido)
endif()
if(FLUIDO_WITH_GPU)
    # The Dawn stack is built and pinned here; the renderer and the
    # headless host link it.
    target_sources(fluido PRIVATE src/rendering/renderer.cpp src/platform/headless.cpp)
    target_link_libraries(fluido PRIVATE $<BUILD_INTERFACE:dawn::webgpu_dawn>)
    target_compile_definitions(fluido PRIVATE FLUIDO_WITH_GPU=1)
endif()
if(FLUIDO_WITH_HOST)
    # SDL3 carries the window, input and clipboard; DWM colors the Windows
    # title bar. The native accessibility adapters ride along: AT-SPI with
    # its GDBus transport on Linux, UIA on Windows, NSAccessibility in
    # Objective-C++ on macOS.
    target_sources(fluido PRIVATE src/platform/host.cpp)
    target_link_libraries(fluido PRIVATE $<BUILD_INTERFACE:SDL3::SDL3>)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(fluido PRIVATE src/accessibility/atspi_adapter.cpp)
        target_link_libraries(fluido PRIVATE $<BUILD_INTERFACE:PkgConfig::FLUIDO_GIO>)
    elseif(WIN32)
        target_sources(fluido PRIVATE src/accessibility/uia_adapter.cpp)
        target_link_libraries(
            fluido
            PRIVATE $<BUILD_INTERFACE:dwmapi>
                    $<BUILD_INTERFACE:uiautomationcore>
                    $<BUILD_INTERFACE:ole32>
                    $<BUILD_INTERFACE:oleaut32>
                    $<BUILD_INTERFACE:uuid>)
    elseif(APPLE)
        target_sources(fluido PRIVATE src/accessibility/nsaccessibility_adapter.mm)
        set_source_files_properties(
            src/accessibility/nsaccessibility_adapter.mm PROPERTIES COMPILE_OPTIONS
            "-fobjc-arc")
        target_link_libraries(
            fluido PRIVATE $<BUILD_INTERFACE:"-framework AppKit">)
    endif()
    target_compile_definitions(fluido PRIVATE FLUIDO_WITH_HOST=1)
endif()

if(MSVC)
    target_compile_options(fluido PRIVATE /W4 /permp-)
else()
    target_compile_options(fluido PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Shader resources, embedded deterministically at build time.
# ---------------------------------------------------------------------------
set(FLUIDO_SHADERS
    shaders/common.wgsl
    shaders/glass.wgsl
    shaders/blur.wgsl
    shaders/shape.wgsl
    shaders/stats.wgsl)
set(FLUIDO_SHADER_OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/shaders.cpp)
add_custom_command(
    OUTPUT ${FLUIDO_SHADER_OUTPUT}
    COMMAND ${CMAKE_COMMAND} -DOUT=${FLUIDO_SHADER_OUTPUT}
            -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -P
            ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_shaders.cmake
    DEPENDS ${FLUIDO_SHADERS} cmake/embed_shaders.cmake
    COMMENT "Embedding WGSL shaders"
    VERBATIM)
target_sources(fluido PRIVATE ${FLUIDO_SHADER_OUTPUT})
target_include_directories(fluido PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(FLUIDO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Examples
# ---------------------------------------------------------------------------
if(FLUIDO_BUILD_EXAMPLES AND FLUIDO_WITH_HOST AND FLUIDO_WITH_GPU AND FLUIDO_WITH_TEXT)
    add_subdirectory(examples)
endif()

# ---------------------------------------------------------------------------
# Install and export
# ---------------------------------------------------------------------------
include(CMakePackageConfigHelpers)

install(
    TARGETS fluido
    EXPORT fluido-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# Public headers: install the whole include/fluido tree so new headers land
# without maintaining a duplicate list.
install(DIRECTORY include/fluido/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/fluido)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/fluido-config-version.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

# The system libraries the text stack needs on this platform, for the
# installed package config (empty without the text stack).
set(FLUIDO_TEXT_SYSTEM_LIBS "")
if(FLUIDO_WITH_TEXT)
    set(FLUIDO_TEXT_SYSTEM_LIBS "${FLUIDO_FONT_LIBS_INSTALL}")
endif()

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

# The dependency link interfaces a consumer needs for static linking are
# recorded in the export by dependencies.cmake.
