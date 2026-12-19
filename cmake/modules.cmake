# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Private domain modules of the Fluido library (ARCHITECTURE.txt section 2).
# Each implemented domain is an OBJECT library with the single public
# include root and a private include root under src/<domain>. The declared
# DEPENDS_ON edges are the architecture's allowed downward imports; the
# actual include graph of the source tree is cross-checked against the same
# edges by scripts/check_dependencies.py (run by scripts/test.sh).

# All module names registered with this function; consumed by the library
# link step in the root CMakeLists.txt.
set_property(GLOBAL PROPERTY FLUIDO_DOMAIN_MODULES "")

function(fluido_add_domain_module domain)
    cmake_parse_arguments(FLUIDO_MODULE "" "" "SOURCES;DEPENDS_ON" ${ARGN})
    if(NOT FLUIDO_MODULE_SOURCES)
        message(FATAL_ERROR "fluido_add_domain_module(${domain}): no SOURCES")
    endif()

    add_library(fluido_${domain} OBJECT)
    target_sources(fluido_${domain} PRIVATE ${FLUIDO_MODULE_SOURCES})
    target_include_directories(
        fluido_${domain}
        PRIVATE ${PROJECT_SOURCE_DIR}/include
                ${PROJECT_SOURCE_DIR}/src/${domain})

    foreach(dependency IN LISTS FLUIDO_MODULE_DEPENDS_ON)
        if(NOT TARGET fluido_${dependency})
            message(FATAL_ERROR
                "fluido_add_domain_module(${domain}): unknown dependency "
                "domain '${dependency}' (domains are added bottom-up)")
        endif()
        # Linking the lower domain's object library propagates its usage
        # requirements and asserts the declared edge in the build graph.
        target_link_libraries(fluido_${domain} PRIVATE fluido_${dependency})
    endforeach()

    set_property(GLOBAL APPEND PROPERTY FLUIDO_DOMAIN_MODULES ${domain})

    set_target_properties(fluido_${domain} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)

    target_compile_definitions(
        fluido_${domain}
        PRIVATE "FLUIDO_API=[[gnu::visibility(\"default\")]]")

    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
       CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(fluido_${domain} PRIVATE
            -Wall -Wextra -Wpedantic)
    endif()
endfunction()
