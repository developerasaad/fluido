// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Minimal test harness of the Fluido test suite: failures are counted and
// printed with file/line, and the suite summary returns nonzero when any
// check fails. Test executables define main() themselves after including
// this header.

#include <cmath>
#include <cstdio>
#include <string_view>

namespace fluido::test {

inline int check_count = 0;
inline int failure_count = 0;

inline void report(bool condition, std::string_view expression, const char* file,
                   int line) {
    ++check_count;
    if (!condition) {
        ++failure_count;
        std::printf("  FAIL %s:%d: %s\n", file, line, expression.data());
    }
}

inline bool near_equals(double a, double b, double tolerance) {
    const double difference = std::fabs(a - b);
    return difference <= tolerance;
}

inline int summary(std::string_view suite) {
    std::printf("%s: %d check(s), %d failure(s)\n", suite.data(), check_count,
                failure_count);
    return failure_count == 0 ? 0 : 1;
}

} // namespace fluido::test

#define CHECK(expr) \
    ::fluido::test::report(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

#define CHECK_EQ(actual, expected)                                  \
    ::fluido::test::report((actual) == (expected),                  \
                           #actual " == " #expected, __FILE__, __LINE__)

#define CHECK_NEAR(actual, expected, tolerance)                        \
    ::fluido::test::report(                                           \
        ::fluido::test::near_equals(static_cast<double>(actual),        \
                                    static_cast<double>(expected),      \
                                    static_cast<double>(tolerance)),    \
        #actual " ~ " #expected " (tol " #tolerance ")", __FILE__, __LINE__)
