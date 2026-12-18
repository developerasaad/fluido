// Private declarations of the embedded WGSL shader sources. The definitions
// are generated at build time by cmake/embed_shaders.cmake from the
// canonical files in shaders/, which are byte-identical to the pinned
// rust-glass reference (see TASKS.md).

#pragma once

namespace fluido::rendering {

extern const char* const common_wgsl;
extern const char* const glass_wgsl;
extern const char* const blur_wgsl;
extern const char* const shape_wgsl;
extern const char* const stats_wgsl;

}  // namespace fluido::rendering
