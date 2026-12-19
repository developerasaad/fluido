// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <string_view>

namespace fluido {

// Public package version. The constants must match project(VERSION) in the
// root CMakeLists.txt; tests/foundation verifies the match.
inline constexpr int version_major = 0;
inline constexpr int version_minor = 1;
inline constexpr int version_patch = 0;

// Dotted release identifier of this build.
constexpr std::string_view version_string() noexcept { return "0.1.0"; }

} // namespace fluido
