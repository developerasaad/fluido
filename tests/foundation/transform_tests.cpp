// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Foundation transform tests (IMPLEMENTATION.txt 7.3): inverse/compose
// roundtrips including singular and non-finite cases, composition order,
// and point mapping.

#include "test_harness.hpp"

#include <fluido/foundation/transform.hpp>

#include <cmath>
#include <limits>

using namespace fluido;

namespace {

void identity_and_factories() {
    CHECK(Transform{}.is_identity());
    CHECK(Transform::identity().is_identity());

    const Point p{3.0F, -4.0F};
    CHECK_EQ(Transform::translation(10.0F, 20.0F).map(p).x, 13.0F);
    CHECK_EQ(Transform::translation(10.0F, 20.0F).map(p).y, 16.0F);
    CHECK_EQ(Transform::scaling(2.0F, 3.0F).map(p).x, 6.0F);
    CHECK_EQ(Transform::scaling(2.0F, 3.0F).map(p).y, -12.0F);

    // Counter-clockwise quarter turn maps (1, 0) onto (0, 1).
    const Transform quarter = Transform::rotation(1.5707963267948966F);
    const Point turned = quarter.map(Point{1.0F, 0.0F});
    CHECK_NEAR(turned.x, 0.0F, 1e-6);
    CHECK_NEAR(turned.y, 1.0F, 1e-6);

    // A full turn returns to the identity mapping within float precision.
    const Transform full = Transform::rotation(6.28318530717958648F);
    const Point spun = full.map(p);
    CHECK_NEAR(spun.x, 3.0F, 1e-5);
    CHECK_NEAR(spun.y, -4.0F, 1e-5);
}

void composition_order() {
    // (a * b)(p) == a(b(p)); scale then translate differs from translate
    // then scale.
    const Transform scale = Transform::scaling(2.0F, 2.0F);
    const Transform move = Transform::translation(10.0F, 0.0F);
    const Point p{1.0F, 1.0F};

    CHECK_EQ((scale * move).map(p).x, 22.0F);  // scale(move(p))
    CHECK_EQ((move * scale).map(p).x, 12.0F);  // move(scale(p))

    const Point inner = move.map(p);
    CHECK_EQ((scale * move).map(p).y, scale.map(inner).y);

    // Associativity of repeated composition, within float rounding of
    // the regrouped products.
    const Transform combo =
        (scale * move) * Transform::rotation(0.5F);
    const Transform combo_grouped =
        scale * (move * Transform::rotation(0.5F));
    CHECK_NEAR(combo.map(p).x, combo_grouped.map(p).x, 1e-5);
    CHECK_NEAR(combo.map(p).y, combo_grouped.map(p).y, 1e-5);
}

void inverse_roundtrips() {
    const Transform cases[]{
        Transform::identity(),
        Transform::translation(-5.0F, 7.5F),
        Transform::scaling(2.0F, 3.0F),
        Transform::scaling(0.25F, 8.0F),
        Transform::rotation(0.7F),
        Transform::rotation(-2.3F),
        Transform::translation(100.0F, -200.0F) *
            Transform::rotation(1.0F) * Transform::scaling(3.0F, 0.5F),
    };
    const Point probes[]{Point{0.0F, 0.0F}, Point{3.5F, -7.25F},
                         Point{-100.0F, 60.0F}, Point{1.0F, 1.0F}};

    for (const Transform& t : cases) {
        const auto inverse = t.inverted();
        CHECK(inverse.has_value());
        for (const Point& p : probes) {
            const Point roundtrip = inverse->map(t.map(p));
            CHECK_NEAR(roundtrip.x, p.x, 1e-4);
            CHECK_NEAR(roundtrip.y, p.y, 1e-4);
        }
        // The composed matrix maps probe points back to themselves.
        const Transform product = t * *inverse;
        for (const Point& p : probes) {
            const Point restored = product.map(p);
            CHECK_NEAR(restored.x, p.x, 1e-4);
            CHECK_NEAR(restored.y, p.y, 1e-4);
        }
    }

    // A translation composed with its inverse is exactly the identity.
    const auto inverse_move =
        Transform::translation(10.0F, 20.0F).inverted();
    CHECK((Transform::translation(10.0F, 20.0F) * *inverse_move)
              .is_identity());
}

void singular_and_nonfinite_inversion() {
    // Singular: zero determinant.
    const auto singular = Transform::scaling(0.0F, 1.0F).inverted();
    CHECK(!singular.has_value());
    CHECK_EQ(singular.error().code(), ErrorCode::InvalidArgument);
    CHECK(!singular.error().message().empty());

    const auto flat = Transform::from_rows(1.0F, 2.0F, 2.0F, 4.0F, 0.0F,
                                           0.0F)
                          .inverted();
    CHECK(!flat.has_value());
    CHECK_EQ(flat.error().code(), ErrorCode::InvalidArgument);

    // Non-finite components fail safely instead of poisoning hit tests.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const Transform poisoned = Transform::from_rows(nan, 0.0F, 0.0F, 1.0F,
                                                    0.0F, 0.0F);
    CHECK(!poisoned.is_finite());
    const auto poisoned_inverse = poisoned.inverted();
    CHECK(!poisoned_inverse.has_value());
    CHECK_EQ(poisoned_inverse.error().code(), ErrorCode::InvalidArgument);

    const Transform infinite =
        Transform::from_rows(std::numeric_limits<float>::infinity(), 0.0F,
                             0.0F, 1.0F, 0.0F, 0.0F);
    CHECK(!infinite.is_finite());
    CHECK(!infinite.inverted().has_value());

    // A valid transform is finite and checks identity precisely.
    CHECK(Transform::scaling(2.0F, 2.0F).is_finite());
    CHECK(!Transform::scaling(2.0F, 2.0F).is_identity());
}

} // namespace

int main() {
    identity_and_factories();
    composition_order();
    inverse_roundtrips();
    singular_and_nonfinite_inversion();
    return ::fluido::test::summary("foundation_transform_tests");
}
