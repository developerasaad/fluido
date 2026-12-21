// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace fluido {

namespace detail {

// Slot/generation storage shared by the identity handle types. A handle
// identifies an object only while the owning registry maps the same slot to
// the same generation; any other value is stale or never issued. Ownership
// stays with the issuing subsystem, which checks validity at use.
//
// Conventions: slot 0 is never issued; generations count from 1. is_valid()
// therefore reports "not the null handle" only; staleness is detected by the
// owner comparing generations. The distinct tag types make handles of one
// owner unusable against another owner's lookup.
template <class Tag>
class SlotGenerationId {
public:
    constexpr SlotGenerationId() = default;

    constexpr SlotGenerationId(std::uint32_t slot, std::uint32_t generation)
        : slot_(slot), generation_(generation) {}

    constexpr bool is_valid() const noexcept { return slot_ != 0; }
    constexpr std::uint32_t slot() const noexcept { return slot_; }
    constexpr std::uint32_t generation() const noexcept { return generation_; }

    friend constexpr bool operator==(const SlotGenerationId& a,
                                     const SlotGenerationId& b) noexcept {
        return a.slot_ == b.slot_ && a.generation_ == b.generation_;
    }
    friend constexpr bool operator!=(const SlotGenerationId& a,
                                     const SlotGenerationId& b) noexcept {
        return !(a == b);
    }
    // Deterministic order: by slot, then generation.
    friend constexpr bool operator<(const SlotGenerationId& a,
                                    const SlotGenerationId& b) noexcept {
        return a.slot_ != b.slot_ ? a.slot_ < b.slot_
                                  : a.generation_ < b.generation_;
    }

private:
    std::uint32_t slot_ = 0;
    std::uint32_t generation_ = 0;
};

struct SurfaceIdTag {};
struct WindowIdTag {};
struct ViewIdTag {};
struct PopupIdTag {};
struct PanelIdTag {};

} // namespace detail

// Identity of a runtime surface, issued by the Runtime surface registry.
using SurfaceId = detail::SlotGenerationId<detail::SurfaceIdTag>;
// Identity of a native application window, issued by the application host.
using WindowId = detail::SlotGenerationId<detail::WindowIdTag>;
// Identity of an attached view, scoped to its surface, issued by the surface
// view registry. A ViewId alone does not name its surface; the scoping
// subsystem carries that relation.
using ViewId = detail::SlotGenerationId<detail::ViewIdTag>;
// Identity of a native popup surface of the application host (a distinct
// role from WindowId; a popup can parent another popup).
using PopupId = detail::SlotGenerationId<detail::PopupIdTag>;
// Identity of a native layer-shell panel surface of the application host.
using PanelId = detail::SlotGenerationId<detail::PanelIdTag>;

} // namespace fluido

// Standard-library customization point for the identity handles, allowed
// because the specialization depends on program-defined types.
namespace std {
template <class Tag>
struct hash<fluido::detail::SlotGenerationId<Tag>> {
    std::size_t operator()(
        const fluido::detail::SlotGenerationId<Tag>& id) const noexcept {
        const std::uint64_t combined =
            (std::uint64_t(id.slot()) << 32) | std::uint64_t(id.generation());
        return std::hash<std::uint64_t>{}(combined);
    }
};
} // namespace std
