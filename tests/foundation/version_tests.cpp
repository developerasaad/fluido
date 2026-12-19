// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Version contract tests: the public constants must match the CMake
// project version (FLUIDO_PROJECT_VERSION is supplied by the test build)
// and the dotted string stays consistent with the constants.

#include "test_harness.hpp"

#include <fluido/version.hpp>

#include <cstdio>
#include <string>

using namespace fluido;

namespace {

std::string dotted_from_constants() {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%d.%d.%d", version_major,
                  version_minor, version_patch);
    return buffer;
}

} // namespace

int main() {
    CHECK_EQ(dotted_from_constants(), std::string(version_string()));
    CHECK_EQ(std::string(version_string()),
             std::string(FLUIDO_PROJECT_VERSION));
    CHECK(version_major >= 0);
    CHECK(version_minor >= 0);
    CHECK(version_patch >= 0);
    return ::fluido::test::summary("foundation_version_tests");
}
