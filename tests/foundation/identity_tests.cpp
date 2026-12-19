// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Foundation identity tests (IMPLEMENTATION.txt 7.3): null/stale handle
// semantics, slot/generation separation, ordering and hashing of the
// distinct identity kinds.

#include "test_harness.hpp"

#include <fluido/foundation/identity.hpp>

#include <functional>
#include <type_traits>
#include <unordered_map>

using namespace fluido;

namespace {

void null_and_valid_handles() {
    // Defaults are the null handle: never issued by any registry.
    CHECK(!SurfaceId{}.is_valid());
    CHECK(!WindowId{}.is_valid());
    CHECK(!ViewId{}.is_valid());

    // Slot 0 is reserved and never valid even with a generation attached.
    CHECK(!ViewId(0, 5).is_valid());
    // A real handle: slot >= 1, generation counting from 1.
    const ViewId issued(1, 1);
    CHECK(issued.is_valid());
    CHECK_EQ(issued.slot(), 1u);
    CHECK_EQ(issued.generation(), 1u);

    // Equality covers both slot and generation: a repeated slot with an
    // older generation represents a stale handle of a retired object.
    const ViewId stale(1, 1);
    const ViewId current(1, 2);
    CHECK_EQ(issued, stale);
    CHECK(!(issued == current));
    CHECK(issued != current);
}

void stale_generation_semantics() {
    // A registry-facing pattern: the same slot reissued at the next
    // generation invalidates the earlier handle. The owner detects
    // staleness by comparing generations; the handle alone stays ordered
    // and hashable so owners can store it as a key.
    const ViewId first(3, 7);
    const ViewId reissued(3, 8);
    CHECK_EQ(first.slot(), reissued.slot());
    CHECK(first.generation() < reissued.generation());
    CHECK(first < reissued);

    // Deterministic order: slot first, then generation.
    CHECK(ViewId(2, 9) < ViewId(3, 1));
    CHECK(ViewId(3, 1) < ViewId(3, 2));
    CHECK(!(ViewId(3, 2) < ViewId(3, 1)));
}

void distinct_kinds_and_hashing() {
    // The identity kinds are distinct types: a SurfaceId cannot be stored
    // where a WindowId or ViewId is expected, so cross-registry misuse is
    // rejected at compile time rather than at lookup time.
    static_assert(!std::is_same_v<SurfaceId, WindowId>);
    static_assert(!std::is_same_v<WindowId, ViewId>);
    static_assert(!std::is_same_v<SurfaceId, ViewId>);

    const SurfaceId surface(1, 1);
    const WindowId window(1, 1);
    const ViewId view(1, 1);
    CHECK(surface.is_valid());
    CHECK(window.is_valid());
    CHECK(view.is_valid());

    // Same-kind hashing is stable and distinguishes generations.
    const std::hash<SurfaceId> surface_hash;
    CHECK(surface_hash(surface) == surface_hash(SurfaceId(1, 1)));
    CHECK(surface_hash(surface) != surface_hash(SurfaceId(1, 2)));

    // Usable as unordered_map keys, the checked-lookup storage pattern;
    // each registry keys its own handle type.
    std::unordered_map<ViewId, int> table;
    table[ViewId(1, 1)] = 10;
    table[ViewId(1, 2)] = 20;
    CHECK_EQ(table[ViewId(1, 1)], 10);
    CHECK_EQ(table[ViewId(1, 2)], 20);
    CHECK(table.find(ViewId(1, 3)) == table.end());  // stale: not present
    CHECK_EQ(table.size(), 2u);
}

} // namespace

int main() {
    null_and_valid_handles();
    stale_generation_semantics();
    distinct_kinds_and_hashing();
    return ::fluido::test::summary("foundation_identity_tests");
}
