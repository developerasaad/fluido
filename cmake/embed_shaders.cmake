# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Embeds the WGSL shaders as C++ string constants: one deterministic build
# step, no runtime file lookup. The files in shaders/ are canonical.
#
# Usage:
#   embed_fluido_shaders(SOURCES common shape composite OUT var)
# generates ${OUT} (a C++ header with extern declarations in namespace
# fluido::graphics::dawn_backend) plus the matching definition file, and
# appends the definition file to the given target's sources.

function(embed_fluido_shaders)
    set(options "")
    set(one_value OUT)
    set(multi_value SOURCES)
    cmake_parse_arguments(FLUIDO_SHADER "${options}" "${one_value}"
                           "${multi_value}" ${ARGN})

    set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/shaders")
    set(decl_file "${generated_dir}/shader_sources.hpp")
    set(def_file "${generated_dir}/shader_sources.cpp")

    file(MAKE_DIRECTORY "${generated_dir}")
    file(WRITE "${decl_file}"
         "// Generated from shaders/*.wgsl by cmake/embed_shaders.cmake. Do not edit.\n"
         "#pragma once\n\n"
         "namespace fluido::graphics::dawn_backend {\n\n")
    file(WRITE "${def_file}"
         "// Generated from shaders/*.wgsl by cmake/embed_shaders.cmake. Do not edit.\n"
         "#include \"shader_sources.hpp\"\n\n")

    foreach(name IN LISTS FLUIDO_SHADER_SOURCES)
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${name}.wgsl" content)
        file(APPEND "${decl_file}"
             "extern const char* const ${name}_wgsl;\n")
        file(APPEND "${def_file}"
             "namespace fluido::graphics::dawn_backend {\n"
             "const char* const ${name}_wgsl =\n"
             "R\"fluido_shader(")
        file(APPEND "${def_file}" "${content}")
        file(APPEND "${def_file}"
             ")fluido_shader\";\n"
             "}  // namespace fluido::graphics::dawn_backend\n\n")
    endforeach()

    file(APPEND "${decl_file}"
         "\n}  // namespace fluido::graphics::dawn_backend\n")

    set(${FLUIDO_SHADER_OUT} "${def_file}" PARENT_SCOPE)
endfunction()

# Embeds the AT-SPI adapter's D-Bus interface introspection
# (src/platform/linux/atspi/interfaces.xml) as one C string constant; the
# same deterministic embedded-asset pattern as the shaders. The generated
# symbol is fluido_linux_atspi_interfaces_xml() in the linux host
# namespace scope (object.cpp declares it).
function(embed_fluido_atspi_xml)
    set(one_value OUT)
    cmake_parse_arguments(FLUIDO_XML "" "${one_value}" "" ${ARGN})

    set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/fluido/atspi")
    file(MAKE_DIRECTORY "${generated_dir}")
    set(decl_file "${generated_dir}/atspi_interfaces_xml.hpp")
    set(def_file "${generated_dir}/atspi_interfaces_xml.cpp")

    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/linux/atspi/interfaces.xml"
         content)

    file(WRITE "${decl_file}"
         "// Generated from src/platform/linux/atspi/interfaces.xml by\n"
         "// cmake/embed_shaders.cmake. Do not edit.\n"
         "#pragma once\n\n"
         "#include <cstddef>\n\n"
         "namespace fluido::linux_host::atspi {\n\n"
         "// The embedded official D-Bus introspection served by this provider.\n"
         "extern const char* fluido_linux_atspi_interfaces_xml;\n"
         "extern std::size_t fluido_linux_atspi_interfaces_xml_length;\n\n"
         "}  // namespace fluido::linux_host::atspi\n")

    file(WRITE "${def_file}"
         "// Generated from src/platform/linux/atspi/interfaces.xml by\n"
         "// cmake/embed_shaders.cmake. Do not edit.\n"
         "#include \"atspi_interfaces_xml.hpp\"\n\n"
         "namespace fluido::linux_host::atspi {\n\n"
         "const char* fluido_linux_atspi_interfaces_xml =\n"
         "R\"fluido_xml(")
    file(APPEND "${def_file}" "${content}")
    file(APPEND "${def_file}"
         ")fluido_xml\";\n"
         "std::size_t fluido_linux_atspi_interfaces_xml_length =\n"
         "    sizeof(R\"fluido_xml(")
    file(APPEND "${def_file}" "${content}")
    file(APPEND "${def_file}"
         ")fluido_xml\") - 1;\n\n"
         "}  // namespace fluido::linux_host::atspi\n")

    set(${FLUIDO_XML_OUT} "${def_file}" PARENT_SCOPE)
endfunction()
