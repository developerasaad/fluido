# Embeds the WGSL shaders as C++ string constants: one deterministic build
# step, no runtime file lookup. The files in shaders/ are canonical; a CI
# check compares their hashes with the pinned reference.

set(SOURCES common glass blur shape stats)

file(WRITE "${OUT}" "// Generated from shaders/*.wgsl by cmake/embed_shaders.cmake. Do not edit.\n")
file(APPEND "${OUT}" "#include \"rendering/shader_sources.hpp\"\n\n")

foreach(name IN LISTS SOURCES)
    file(READ "${SRC}/shaders/${name}.wgsl" content)
    # Raw string literal; the delimiter never occurs in WGSL sources.
    file(APPEND "${OUT}" "namespace fluido::rendering {\n")
    file(APPEND "${OUT}" "const char* const ${name}_wgsl =\nR\"fluido_shader(")
    file(APPEND "${OUT}" "${content}")
    file(APPEND "${OUT}" ")fluido_shader\";\n}  // namespace fluido::rendering\n\n")
endforeach()
