// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: the layout assembly entry shared between
// text_system.cpp (cache + service) and text_layout.cpp (the algorithm).

#include <fluido/foundation/error.hpp>
#include <fluido/text/text_layout.hpp>
#include <fluido/text/text_system.hpp>

namespace fluido::text {

class FontDatabase;

// Private-domain construction and assembly of TextLayout payloads.
// text_layout.cpp owns the implementation; TextSystem calls through here
// so the payload stays constructed only by the owning unit.
struct LayoutFactory {
    [[nodiscard]] static Result<TextLayout> assemble(
        std::string_view text, const TextStyle& style,
        const TextConstraints& constraints, TextDirectionFlag direction,
        FontDatabase& database);

    // Wraps an assembled payload in the value type (this header may name
    // TextLayout::Impl through the declared friendship).
    static TextLayout build(
        std::shared_ptr<const TextLayout::Impl>&& payload) noexcept;
};

} // namespace fluido::text
