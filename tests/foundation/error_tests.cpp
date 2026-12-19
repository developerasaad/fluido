// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Foundation error/result tests (IMPLEMENTATION.txt 7.3): ErrorCode
// classification, Error diagnostics and Result value/error paths.

#include "test_harness.hpp"

#include <fluido/foundation/error.hpp>

#include <string>
#include <utility>

using namespace fluido;

namespace {

void error_codes_and_labels() {
    // Every code has a distinct stable label for diagnostics and logs.
    CHECK_EQ(to_string(ErrorCode::InvalidArgument), std::string("InvalidArgument"));
    CHECK_EQ(to_string(ErrorCode::InvalidState), std::string("InvalidState"));
    CHECK_EQ(to_string(ErrorCode::InvalidHandle), std::string("InvalidHandle"));
    CHECK_EQ(to_string(ErrorCode::Unsupported), std::string("Unsupported"));
    CHECK_EQ(to_string(ErrorCode::NativeFailure), std::string("NativeFailure"));
    CHECK_EQ(to_string(ErrorCode::GpuFailure), std::string("GpuFailure"));
    CHECK_EQ(to_string(ErrorCode::DeviceLost), std::string("DeviceLost"));
    CHECK_EQ(to_string(ErrorCode::OutOfMemory), std::string("OutOfMemory"));
    CHECK_EQ(to_string(ErrorCode::IoFailure), std::string("IoFailure"));
    CHECK_EQ(to_string(ErrorCode::Cancelled), std::string("Cancelled"));

    // All ten codes map to distinct labels.
    const ErrorCode all[]{ErrorCode::InvalidArgument,
                          ErrorCode::InvalidState, ErrorCode::InvalidHandle,
                          ErrorCode::Unsupported, ErrorCode::NativeFailure,
                          ErrorCode::GpuFailure, ErrorCode::DeviceLost,
                          ErrorCode::OutOfMemory, ErrorCode::IoFailure,
                          ErrorCode::Cancelled};
    for (ErrorCode a : all) {
        for (ErrorCode b : all) {
            CHECK_EQ((a == b), (to_string(a) == to_string(b)));
        }
    }
}

void error_diagnostics() {
    const Error missing(ErrorCode::InvalidArgument,
                        "create_surface: metrics epoch is stale");
    CHECK_EQ(missing.code(), ErrorCode::InvalidArgument);
    CHECK_EQ(missing.message(),
             std::string("create_surface: metrics epoch is stale"));

    // Message content survives copies and moves.
    Error moved = missing;
    CHECK_EQ(moved.message(), missing.message());
    Error target{ErrorCode::Unsupported, "unused"};
    target = Error{ErrorCode::GpuFailure, "queue submit failed"};
    CHECK_EQ(target.code(), ErrorCode::GpuFailure);
    CHECK_EQ(target.message(), std::string("queue submit failed"));

    // The default error classifies as InvalidState with an empty message;
    // ordinary APIs never return it silently.
    const Error defaulted;
    CHECK_EQ(defaulted.code(), ErrorCode::InvalidState);
    CHECK(defaulted.message().empty());
}

void result_value_and_error_paths() {
    const Result<int> value{7};
    CHECK(value.has_value());
    CHECK_EQ(*value, 7);
    CHECK_EQ(value.value(), 7);

    const Result<int> failure =
        std::unexpected(Error{ErrorCode::OutOfMemory, "atlas page"});
    CHECK(!failure.has_value());
    CHECK_EQ(failure.error().code(), ErrorCode::OutOfMemory);
    CHECK_EQ(failure.error().message(), std::string("atlas page"));

    // Diagnostics survive transport through Result.
    CHECK_EQ(to_string(failure.error().code()), std::string("OutOfMemory"));

    // Result<void> models a fallible operation without a payload.
    const Result<void> ok{};
    CHECK(ok.has_value());
    const Result<void> rejected =
        std::unexpected(Error{ErrorCode::Unsupported, "no IME"});
    CHECK(!rejected.has_value());
    CHECK_EQ(rejected.error().code(), ErrorCode::Unsupported);

    // Monadic use: transform chains preserve the error.
    const Result<int> chained = failure.transform([](int v) { return v * 2; });
    CHECK(!chained.has_value());
    CHECK_EQ(chained.error().code(), ErrorCode::OutOfMemory);
}

} // namespace

int main() {
    error_codes_and_labels();
    error_diagnostics();
    result_value_and_error_paths();
    return ::fluido::test::summary("foundation_error_tests");
}
