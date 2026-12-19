// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <cmath>

#include <fluido/text/text_style.hpp>

namespace fluido {

TextStyleMetrics TextStyle::nominal_metrics(TextRole role) noexcept {
    switch (role) {
    case TextRole::Heading:
        return {21.0F, 600, 28.0F};
    case TextRole::SectionHeading:
        return {16.0F, 600, 22.0F};
    case TextRole::Body:
        return {14.0F, 400, 20.0F};
    case TextRole::Secondary:
        return {13.0F, 400, 19.0F};
    case TextRole::Control:
        return {13.0F, 500, 18.0F};
    case TextRole::Caption:
        return {12.0F, 400, 17.0F};
    case TextRole::Monospace:
        return {13.0F, 400, 19.0F};
    }
    return {14.0F, 400, 20.0F};
}

} // namespace fluido
