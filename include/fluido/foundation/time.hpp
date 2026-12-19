// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <limits>

namespace fluido {

// A signed duration on the monotonic time base, stored in nanoseconds.
// Foundation defines the arithmetic; hosts (including the deterministic
// headless clock) supply the actual timestamps. Valid durations fit in the
// int64 nanoseconds range, roughly 292 years in either direction.
class Duration {
public:
    constexpr Duration() = default;

    static constexpr Duration from_nanoseconds(std::int64_t count) noexcept {
        return Duration(count);
    }
    // From-unit factories round to the nearest nanosecond count. Out-of-range
    // values saturate to the int64 limits; a non-finite input has no order
    // and collapses to the zero duration.
    static constexpr Duration from_microseconds(double count) noexcept {
        return Duration(saturate_from(count, 1e3));
    }
    static constexpr Duration from_milliseconds(double count) noexcept {
        return Duration(saturate_from(count, 1e6));
    }
    static constexpr Duration from_seconds(double count) noexcept {
        return Duration(saturate_from(count, 1e9));
    }

    constexpr std::int64_t count_nanoseconds() const noexcept { return count_; }
    constexpr double to_microseconds() const noexcept {
        return double(count_) / 1e3;
    }
    constexpr double to_milliseconds() const noexcept {
        return double(count_) / 1e6;
    }
    constexpr double to_seconds() const noexcept {
        return double(count_) / 1e9;
    }

    constexpr bool is_zero() const noexcept { return count_ == 0; }
    constexpr bool is_negative() const noexcept { return count_ < 0; }
    constexpr bool is_positive() const noexcept { return count_ > 0; }

    constexpr Duration& operator+=(const Duration& other) noexcept {
        count_ += other.count_;
        return *this;
    }
    constexpr Duration& operator-=(const Duration& other) noexcept {
        count_ -= other.count_;
        return *this;
    }

    friend constexpr Duration operator+(const Duration& a,
                                        const Duration& b) noexcept {
        return Duration(a.count_ + b.count_);
    }
    friend constexpr Duration operator-(const Duration& a,
                                        const Duration& b) noexcept {
        return Duration(a.count_ - b.count_);
    }
    friend constexpr Duration operator-(const Duration& a) noexcept {
        return Duration(-a.count_);
    }

    friend constexpr bool operator==(const Duration& a,
                                     const Duration& b) noexcept {
        return a.count_ == b.count_;
    }
    friend constexpr bool operator!=(const Duration& a,
                                     const Duration& b) noexcept {
        return !(a == b);
    }
    friend constexpr bool operator<(const Duration& a,
                                    const Duration& b) noexcept {
        return a.count_ < b.count_;
    }
    friend constexpr bool operator<=(const Duration& a,
                                     const Duration& b) noexcept {
        return a.count_ <= b.count_;
    }
    friend constexpr bool operator>(const Duration& a,
                                    const Duration& b) noexcept {
        return b < a;
    }
    friend constexpr bool operator>=(const Duration& a,
                                     const Duration& b) noexcept {
        return b <= a;
    }

    static constexpr Duration zero() noexcept { return Duration(); }

private:
    constexpr explicit Duration(std::int64_t count) noexcept : count_(count) {}

    // Round to the nearest nanosecond count, saturating at the int64 range.
    static constexpr std::int64_t saturate_from(double count,
                                               double scale) noexcept {
        const double nanoseconds = count * scale;
        if (nanoseconds != nanoseconds) {
            return 0;
        }
        const double lower = double(std::numeric_limits<std::int64_t>::min());
        const double upper = double(std::numeric_limits<std::int64_t>::max());
        if (nanoseconds <= lower) {
            return std::numeric_limits<std::int64_t>::min();
        }
        if (nanoseconds >= upper) {
            return std::numeric_limits<std::int64_t>::max();
        }
        return nanoseconds >= 0.0 ? std::int64_t(nanoseconds + 0.5)
                                  : std::int64_t(nanoseconds - 0.5);
    }

    std::int64_t count_ = 0;
};

// A timestamp on a monotonic clock whose epoch is defined by the supplying
// host; only differences and offsets between MonotonicTime values are
// meaningful. The value is a nanosecond count on that clock, held as int64.
class MonotonicTime {
public:
    constexpr MonotonicTime() = default;

    static constexpr MonotonicTime from_nanoseconds(
        std::int64_t count) noexcept {
        return MonotonicTime(count);
    }
    constexpr std::int64_t count_nanoseconds() const noexcept { return count_; }

    friend constexpr Duration operator-(const MonotonicTime& later,
                                       const MonotonicTime& earlier) noexcept {
        return Duration::from_nanoseconds(later.count_ - earlier.count_);
    }
    friend constexpr MonotonicTime operator+(const MonotonicTime& time,
                                             const Duration& offset) noexcept {
        return MonotonicTime(time.count_ + offset.count_nanoseconds());
    }
    friend constexpr MonotonicTime operator-(const MonotonicTime& time,
                                             const Duration& offset) noexcept {
        return MonotonicTime(time.count_ - offset.count_nanoseconds());
    }

    friend constexpr bool operator==(const MonotonicTime& a,
                                     const MonotonicTime& b) noexcept {
        return a.count_ == b.count_;
    }
    friend constexpr bool operator!=(const MonotonicTime& a,
                                     const MonotonicTime& b) noexcept {
        return !(a == b);
    }
    friend constexpr bool operator<(const MonotonicTime& a,
                                    const MonotonicTime& b) noexcept {
        return a.count_ < b.count_;
    }
    friend constexpr bool operator<=(const MonotonicTime& a,
                                     const MonotonicTime& b) noexcept {
        return a.count_ <= b.count_;
    }
    friend constexpr bool operator>(const MonotonicTime& a,
                                    const MonotonicTime& b) noexcept {
        return b < a;
    }
    friend constexpr bool operator>=(const MonotonicTime& a,
                                     const MonotonicTime& b) noexcept {
        return b <= a;
    }

private:
    constexpr explicit MonotonicTime(std::int64_t count) noexcept
        : count_(count) {}

    std::int64_t count_ = 0;
};

} // namespace fluido
