# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# The applications of the Phase 6 testing package (the owner's mandate):
# the native demonstration application and the hardware diagnostics
# tool. Both are ordinary public-API consumers of the installed library
# surface; the diagnostics additionally uses the opt-in embedding C API
# for its adapter enumeration and the platform substrate (libwayland-
# client, GDBus) for its compositor and accessibility-bus reports - the
# same vendor seams the library defines (scripts/check_dependencies.py
# records them for this exact source file).

add_executable(fluido_demo fluido_demo.cpp)
set_target_properties(fluido_demo PROPERTIES OUTPUT_NAME "fluido-demo")
target_link_libraries(fluido_demo PRIVATE fluido)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(fluido_demo PRIVATE -Wall -Wextra)
endif()

add_executable(fluido_diagnostics fluido_diagnostics.cpp)
set_target_properties(fluido_diagnostics
    PROPERTIES OUTPUT_NAME "fluido-diagnostics")
target_link_libraries(fluido_diagnostics
    PRIVATE fluido dawn::webgpu_dawn PkgConfig::FLUIDO_WAYLAND_STACK)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR
   CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(fluido_diagnostics PRIVATE -Wall -Wextra)
endif()
