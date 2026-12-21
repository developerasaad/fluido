# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Build-time generation of the Wayland protocol client bindings
# (ARCHITECTURE.txt section 10: "Wayland protocol XML and scanner are
# build-time inputs; generated bindings are private").
#
# The standard protocols come from the system wayland-protocols package
# (located through pkg-config, the same resolution as the installed
# substrate libraries; each entry names its exact XML so an older package
# fails to configure instead of silently binding a wrong protocol
# version). The wlr-protocols inputs that the package does not ship (layer
# shell plus the protocol-fixture extensions of the native tests) are
# committed under protocols/ with their upstream MIT-licensed copyright
# text intact.
#
# fluido_generate_wayland_protocols(
#     LIBRARY_PROTOCOLS <name>...     # protocols the library links
#     TEST_PROTOCOLS <name>...         # protocols only the test fixtures use
#     OUT_SOURCES <var>               # receives the library .c files
#     OUT_TEST_SOURCES <var>          # receives the test-only .c files
#     OUT_INCLUDE_DIR <var>)          # receives the generated include dir
#
# The generated headers are inputs of every consuming unit (the platform
# domain and the protocol-fixture tests include "<name>-protocol.h"), so
# the function also defines one generation target that depends on every
# generated header and source; a consumer must add_dependencies() on it
# (returned through OUT_GENERATION_TARGET) so the headers exist before
# any of its units compile - ninja otherwise races the object builds
# against the scanner custom commands.
#
# The generated bindings are <name>-protocol.h/.c, exactly the names the
# sources include; the .c files are private-code (client side only).

# name -> exact XML path. Entries under protocols/ resolve against the
# repository; every other entry resolves against the system
# wayland-protocols pkgdatadir.
set(FLUIDO_WAYLAND_PROTOCOL_PATHS
    xdg-shell          "stable/xdg-shell/xdg-shell.xml"
    viewporter         "stable/viewporter/viewporter.xml"
    presentation-time  "stable/presentation-time/presentation-time.xml"
    fractional-scale   "staging/fractional-scale/fractional-scale-v1.xml"
    cursor-shape       "staging/cursor-shape/cursor-shape-v1.xml"
    text-input         "unstable/text-input/text-input-unstable-v3.xml"
    xdg-decoration     "unstable/xdg-decoration/xdg-decoration-unstable-v1.xml"
    # cursor-shape's set_shape request takes a zwp_tablet_tool_v2
    # argument: the scanner emits the cross-protocol reference and the
    # tablet binding must be linked beside it (the remaining extern
    # interface references of the generated files resolve within their
    # own units or libwayland-client).
    tablet             "unstable/tablet/tablet-unstable-v2.xml"
    wlr-layer-shell    "protocols/wlr-layer-shell-unstable-v1.xml"
    input-method       "protocols/input-method-unstable-v2.xml"
    wlr-virtual-pointer "protocols/wlr-virtual-pointer-unstable-v1.xml"
    virtual-keyboard   "protocols/virtual-keyboard-unstable-v1.xml"
    wlr-output-management "protocols/wlr-output-management-unstable-v1.xml")

function(_fluido_protocol_xml out_var name)
    set(entries "${FLUIDO_WAYLAND_PROTOCOL_PATHS}")
    while(entries)
        list(POP_FRONT entries entry_name)
        list(POP_FRONT entries entry_path)
        if(entry_name STREQUAL name)
            if(entry_path MATCHES "^protocols/")
                set(resolved "${CMAKE_CURRENT_SOURCE_DIR}/${entry_path}")
            else()
                execute_process(
                    COMMAND ${PKG_CONFIG_EXECUTABLE}
                            --variable=pkgdatadir wayland-protocols
                    OUTPUT_VARIABLE pkgdatadir
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    RESULT_VARIABLE result)
                if(NOT result EQUAL 0 OR NOT pkgdatadir)
                    message(FATAL_ERROR
                        "fluido_generate_wayland_protocols: the "
                        "wayland-protocols pkg-config package is required "
                        "to resolve '${name}'")
                endif()
                set(resolved "${pkgdatadir}/${entry_path}")
            endif()
            if(NOT EXISTS "${resolved}")
                message(FATAL_ERROR
                    "fluido_generate_wayland_protocols: protocol XML of "
                    "'${name}' is missing: ${resolved} (install the "
                    "wayland-protocols package of the pinned baseline)")
            endif()
            set(${out_var} "${resolved}" PARENT_SCOPE)
            return()
        endif()
    endwhile()
    message(FATAL_ERROR
        "fluido_generate_wayland_protocols: unknown protocol '${name}'")
endfunction()

function(_fluido_generate_protocol name sources_var)
    _fluido_protocol_xml(xml "${name}")
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/protocols")
    set(header "${dir}/${name}-protocol.h")
    set(code "${dir}/${name}-protocol.c")
    add_custom_command(
        OUTPUT "${header}"
        COMMAND ${WAYLAND_SCANNER} client-header "${xml}" "${header}"
        DEPENDS "${xml}"
        COMMENT "wayland-scanner client-header ${name}"
        VERBATIM)
    add_custom_command(
        OUTPUT "${code}"
        COMMAND ${WAYLAND_SCANNER} private-code "${xml}" "${code}"
        DEPENDS "${xml}"
        COMMENT "wayland-scanner private-code ${name}"
        VERBATIM)
    list(APPEND ${sources_var} "${code}")
    set(${sources_var} "${${sources_var}}" PARENT_SCOPE)
endfunction()

function(fluido_generate_wayland_protocols)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    find_package(PkgConfig REQUIRED)
    cmake_parse_arguments(FLUIDO_WP ""
        "OUT_SOURCES;OUT_TEST_SOURCES;OUT_INCLUDE_DIR;OUT_GENERATION_TARGET"
        "LIBRARY_PROTOCOLS;TEST_PROTOCOLS" ${ARGN})
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/protocols")
    file(MAKE_DIRECTORY "${dir}")
    set(library_sources "")
    set(test_sources "")
    set(all_outputs "")
    foreach(name IN LISTS FLUIDO_WP_LIBRARY_PROTOCOLS)
        _fluido_generate_protocol("${name}" library_sources)
        list(APPEND all_outputs "${dir}/${name}-protocol.h"
             "${dir}/${name}-protocol.c")
    endforeach()
    foreach(name IN LISTS FLUIDO_WP_TEST_PROTOCOLS)
        _fluido_generate_protocol("${name}" test_sources)
        list(APPEND all_outputs "${dir}/${name}-protocol.h"
             "${dir}/${name}-protocol.c")
    endforeach()
    # Every generated header and source in one ordered generation target:
    # consumers add_dependencies() on it so no object file can compile
    # before the scanner finished (the private-code files alone ordering
    # before a consumer is not sufficient - the headers are separate
    # custom-command outputs of the same directory).
    add_custom_target(fluido_wayland_protocol_generation
        DEPENDS ${all_outputs})
    if(FLUIDO_WP_OUT_SOURCES)
        set(${FLUIDO_WP_OUT_SOURCES} "${library_sources}" PARENT_SCOPE)
    endif()
    if(FLUIDO_WP_OUT_TEST_SOURCES)
        set(${FLUIDO_WP_OUT_TEST_SOURCES} "${test_sources}" PARENT_SCOPE)
    endif()
    if(FLUIDO_WP_OUT_INCLUDE_DIR)
        set(${FLUIDO_WP_OUT_INCLUDE_DIR} "${dir}" PARENT_SCOPE)
    endif()
    if(FLUIDO_WP_OUT_GENERATION_TARGET)
        set(${FLUIDO_WP_OUT_GENERATION_TARGET}
            "fluido_wayland_protocol_generation" PARENT_SCOPE)
    endif()
endfunction()
