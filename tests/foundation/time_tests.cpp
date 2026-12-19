// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Foundation time tests (IMPLEMENTATION.txt 7.3): explicit-unit duration
// arithmetic, saturation at the int64 nanoseconds range, and monotonic
// timestamp differences and offsets.

#include "test_harness.hpp"

#include <fluido/foundation/time.hpp>

#include <limits>

using namespace fluido;

namespace {

void duration_units_and_arithmetic() {
    constexpr Duration one_second = Duration::from_seconds(1.0);
    CHECK_EQ(one_second.count_nanoseconds(), 1'000'000'000LL);

    CHECK_EQ(Duration::from_milliseconds(250.0).count_nanoseconds(),
             250'000'000LL);
    CHECK_EQ(Duration::from_microseconds(-3.0).count_nanoseconds(),
             -3'000LL);
    CHECK_EQ(Duration::from_nanoseconds(42LL).count_nanoseconds(), 42LL);

    CHECK_NEAR(one_second.to_seconds(), 1.0, 1e-12);
    CHECK_NEAR(Duration::from_milliseconds(1.5).to_milliseconds(), 1.5, 1e-9);

    // Rounding to nearest with half away from zero.
    CHECK_EQ(Duration::from_microseconds(0.5).count_nanoseconds(), 500LL);
    CHECK_EQ(Duration::from_microseconds(-0.5).count_nanoseconds(), -500LL);
    CHECK_EQ(Duration::from_seconds(1.5e-9).count_nanoseconds(), 2LL);

    const Duration quarter = Duration::from_seconds(0.25);
    const Duration sum = one_second + quarter;
    CHECK_EQ(sum.count_nanoseconds(), 1'250'000'000LL);
    CHECK_EQ((one_second - quarter).count_nanoseconds(), 750'000'000LL);
    CHECK_EQ((-quarter).count_nanoseconds(), -250'000'000LL);
    CHECK(Duration::from_seconds(1.0) > quarter);
    CHECK(Duration::zero().is_zero());
    CHECK(quarter.is_positive());
    CHECK(!quarter.is_negative());
}

void duration_saturation_and_garbage() {
    // Out-of-range values saturate instead of overflowing int64.
    const Duration huge = Duration::from_seconds(1.0e300);
    CHECK_EQ(huge.count_nanoseconds(),
             std::numeric_limits<std::int64_t>::max());
    CHECK_EQ(Duration::from_seconds(-1.0e300).count_nanoseconds(),
             std::numeric_limits<std::int64_t>::min());
    // A non-finite input has no order and collapses to zero.
    CHECK(Duration::from_seconds(std::numeric_limits<double>::quiet_NaN())
              .is_zero());
    // Infinity saturates at the positive limit.
    CHECK_EQ(
        Duration::from_seconds(std::numeric_limits<double>::infinity())
            .count_nanoseconds(),
        std::numeric_limits<std::int64_t>::max());

    // Smallest unit stays exact at the int64 boundary.
    CHECK_EQ(Duration::from_nanoseconds(
                     std::numeric_limits<std::int64_t>::min())
                 .count_nanoseconds(),
             std::numeric_limits<std::int64_t>::min());
}

void monotonic_time_arithmetic() {
    const MonotonicTime start = MonotonicTime::from_nanoseconds(1'000'000'000LL);
    const MonotonicTime later = start + Duration::from_milliseconds(250.0);
    const Duration elapsed = later - start;
    CHECK_EQ(elapsed.count_nanoseconds(), 250'000'000LL);

    const MonotonicTime earlier = start - Duration::from_seconds(1.0);
    CHECK((earlier < start));
    CHECK((start < later));
    CHECK_EQ((later - later).count_nanoseconds(), 0LL);

    // Offsets compose: (t + a) - t == a for exact nanosecond values.
    const Duration offset = Duration::from_nanoseconds(123'456'789LL);
    const MonotonicTime shifted = start + offset;
    CHECK_EQ((shifted - start).count_nanoseconds(), offset.count_nanoseconds());

    // Difference order matters and keeps the sign.
    CHECK_EQ((start - later).count_nanoseconds(), -250'000'000LL);
    CHECK((later - start).is_positive());
    CHECK(!(start - later).is_positive());

    // Default MonotonicTime is a defined epoch point, comparable.
    CHECK(MonotonicTime{} == MonotonicTime::from_nanoseconds(0));
    CHECK_EQ((start - MonotonicTime{}).count_nanoseconds(),
             1'000'000'000LL);
}

} // namespace

int main() {
    duration_units_and_arithmetic();
    duration_saturation_and_garbage();
    monotonic_time_arithmetic();
    return ::fluido::test::summary("foundation_time_tests");
}
