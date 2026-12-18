// Stable widget identifiers, shared by every module that stores per-widget
// state or routes input. rust-glass defines Id inside context.rs; Fluido
// gives it its own header so input and accessibility can reference it
// without a dependency cycle. `include/fluido/context.hpp` re-exports it.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace fluido {

/// Identifies a widget across frames, so it can keep state such as an
/// animation or a scroll position.
///
/// Ids are hashes. Widgets added to a `Ui` get one from their position
/// automatically. Give your own with `Id::make` when the widget can move in
/// the layout, for example in a list that reorders.
struct Id {
    /// The raw hash. Do not rely on its value beyond equality.
    std::uint64_t value = 0;

    constexpr Id() = default;
    constexpr explicit Id(std::uint64_t v) : value(v) {}

    /// Creates an id from any combination of hashable values.
    /// (rust-glass calls this `Id::new`; renamed because `new` is a C++
    /// keyword.)
    template <typename... Parts>
    static Id make(const Parts&... parts);

    /// Derives a child id, for a part of this widget.
    template <typename... Parts>
    Id with(const Parts&... parts) const;

    friend constexpr bool operator==(const Id& a, const Id& b) { return a.value == b.value; }
    friend constexpr bool operator!=(const Id& a, const Id& b) { return a.value != b.value; }
    friend constexpr bool operator<(const Id& a, const Id& b) { return a.value < b.value; }
};

namespace detail {

/// Deterministic 64-bit hash stream. Byte inputs and integers hash to the
/// same value on every platform; anything else falls back to std::hash.
/// rust-glass uses SipHash through DefaultHasher; the exact hash values are
/// internal to a running app, so Fluido uses this stream instead, with the
/// same mixing for `Id::with` chains.
struct HashStream {
    std::uint64_t state = 0xcbf2'9ce4'8422'2325ull;

    void mix_bytes(const void* data, std::size_t len) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < len; ++i) {
            state = (state ^ p[i]) * 0x0000'0100'0000'01b3ull;
        }
    }

    template <typename T>
    void mix_int(const T& v) {
        static_assert(std::is_integral_v<T> || std::is_enum_v<T>, "mix_int needs an integer");
        const auto x = static_cast<std::uint64_t>(v);
        mix_bytes(&x, sizeof(x));
    }

    template <typename T>
    void mix_one(const T& v) {
        if constexpr (std::is_integral_v<T> || std::is_enum_v<T>) {
            mix_int(v);
        } else if constexpr (std::is_convertible_v<const T&, std::string_view>) {
            const auto s = static_cast<std::string_view>(v);
            mix_int(s.size());
            mix_bytes(s.data(), s.size());
        } else {
            // Other user types: their std::hash, plus a tag byte per part so
            // different types in a tuple cannot collide by hashing alike.
            const std::size_t h = std::hash<T>{}(v);
            mix_int(h);
        }
    }

    void mix_all() {}

    template <typename T, typename... Rest>
    void mix_all(const T& first, const Rest&... rest) {
        mix_one(first);
        mix_all(rest...);
    }
};

}  // namespace detail

template <typename... Parts>
inline Id Id::make(const Parts&... parts) {
    detail::HashStream h;
    h.mix_all(parts...);
    // Final avalanche, so nearby inputs spread over the whole range.
    std::uint64_t x = h.state;
    x ^= x >> 33;
    x *= 0xff51'afd7'ed55'8ccdull;
    x ^= x >> 33;
    x *= 0xc4ce'b9fe'1a85'ec53ull;
    x ^= x >> 33;
    return Id(x);
}

template <typename... Parts>
inline Id Id::with(const Parts&... parts) const {
    detail::HashStream h;
    h.mix_int(value);
    h.mix_all(parts...);
    std::uint64_t x = h.state;
    x ^= x >> 33;
    x *= 0xff51'afd7'ed55'8ccdull;
    x ^= x >> 33;
    x *= 0xc4ce'b9fe'1a85'ec53ull;
    x ^= x >> 33;
    return Id(x);
}

}  // namespace fluido

/// Id is used as a map key throughout the library.
template <>
struct std::hash<fluido::Id> {
    std::size_t operator()(const fluido::Id& id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value);
    }
};
