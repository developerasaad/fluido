// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/graphics/painter.hpp>

#include <cmath>
#include <utility>

#include "display_list.hpp"

namespace fluido {

namespace {

[[nodiscard]] bool color_is_finite(const Color& color) noexcept {
    return std::isfinite(color.red()) && std::isfinite(color.green()) &&
           std::isfinite(color.blue()) && std::isfinite(color.alpha());
}

// Whether a recorded list contains text draws.
[[nodiscard]] bool list_has_text(const DisplayList& list) noexcept {
    for (const DisplayList::Command& command : list.commands()) {
        if (command.kind == DisplayList::Kind::Draw &&
            command.draw.form == DisplayList::Draw::Form::Text) {
            return true;
        }
    }
    return false;
}

// Painter errors carry the operation name in the diagnostic.
[[nodiscard]] Error record_error(const char* operation,
                                 const std::string& reason) {
    return Error(ErrorCode::InvalidArgument,
                 std::string("Painter::") + operation + ": " + reason);
}

} // namespace

struct Painter::Impl {
    DisplayList list;
    // LIFO stack of the open scope kinds; a Scope token pops the kind its
    // push left on top, so nesting order is exact.
    std::vector<DisplayList::Kind> open_scopes;
};

Painter::Painter() : impl_(std::make_unique<Impl>()) {}
Painter::~Painter() = default;
Painter::Painter(Painter&&) noexcept = default;
Painter& Painter::operator=(Painter&&) noexcept = default;

// --- Fills and draws ---------------------------------------------------------

void Painter::fill_rect(const Rect& rect, const Color& color) {
    draw_material(Shape::rectangle(rect), Material::solid(SolidMaterial{color}));
}

void Painter::fill_rounded_rect(const Rect& rect, float corner_radius,
                                 const Color& color) {
    draw_material(Shape::rounded_rect(rect, corner_radius),
                  Material::solid(SolidMaterial{color}));
}

void Painter::fill_ellipse(const Rect& bounds, const Color& color) {
    draw_material(Shape::ellipse(bounds), Material::solid(SolidMaterial{color}));
}

void Painter::fill_path(const Path& path, const Color& color) {
    if (!color_is_finite(color)) {
        impl_->list.mark_failed();
        return;
    }
    DisplayList::Draw draw;
    draw.form = DisplayList::Draw::Form::PathFill;
    draw.path = path;
    draw.color = color;
    DisplayList::Command command;
    command.kind = DisplayList::Kind::Draw;
    command.draw = draw;
    impl_->list.push(command);
}

void Painter::stroke_path(const Path& path, const StrokeStyle& style,
                          const Color& color) {
    if (!style.is_valid() || !color_is_finite(color) || !path.is_valid()) {
        impl_->list.mark_failed();
        return;
    }
    DisplayList::Draw draw;
    draw.form = DisplayList::Draw::Form::PathStroke;
    draw.path = path;
    draw.stroke = style;
    draw.color = color;
    DisplayList::Command command;
    command.kind = DisplayList::Kind::Draw;
    command.draw = draw;
    impl_->list.push(command);
}

void Painter::draw_material(const Shape& shape, const Material& material) {
    if (!shape.is_valid() || !material.is_valid()) {
        impl_->list.mark_failed();
        return;
    }
    DisplayList::Draw draw;
    draw.form = DisplayList::Draw::Form::Shape;
    draw.shape = shape;
    draw.material = material;
    DisplayList::Command command;
    command.kind = DisplayList::Kind::Draw;
    command.draw = draw;
    impl_->list.push(command);
}

void Painter::draw_image(const Image& image, const Rect& destination) {
    if (!image.is_valid() || !destination.is_valid()) {
        impl_->list.mark_failed();
        return;
    }
    DisplayList::Draw draw;
    draw.form = DisplayList::Draw::Form::Image;
    draw.image = image.id();
    draw.image_size = image.size();
    draw.destination = destination;
    DisplayList::Command command;
    command.kind = DisplayList::Kind::Draw;
    command.draw = draw;
    impl_->list.push(command);
}

void Painter::draw_text(const TextLayout& layout, const Point& position,
                        const Color& color) {
    if (!layout.is_valid() || !position.is_finite() ||
        !color_is_finite(color)) {
        impl_->list.mark_failed();
        return;
    }
    DisplayList::Draw draw;
    draw.form = DisplayList::Draw::Form::Text;
    draw.layout = layout;
    draw.position = position;
    draw.color = color;
    DisplayList::Command command;
    command.kind = DisplayList::Kind::Draw;
    command.draw = draw;
    impl_->list.push(command);
}

// --- Scopes ------------------------------------------------------------------

Painter::Scope Painter::clip(const Rect& rect) {
    DisplayList::Command command;
    command.kind = DisplayList::Kind::PushClip;
    command.clip = rect;
    impl_->list.push(command);
    impl_->open_scopes.push_back(DisplayList::Kind::PushClip);
    return Scope(this);
}

Painter::Scope Painter::transform(const Transform& transform) {
    if (!transform.is_finite()) {
        impl_->list.mark_failed();
        return Scope(nullptr);
    }
    DisplayList::Command command;
    command.kind = DisplayList::Kind::PushTransform;
    command.transform = transform;
    impl_->list.push(command);
    impl_->open_scopes.push_back(DisplayList::Kind::PushTransform);
    return Scope(this);
}

Painter::Scope Painter::opacity(float alpha) {
    if (!(alpha >= 0.0F) || !(alpha <= 1.0F) || !std::isfinite(alpha)) {
        impl_->list.mark_failed();
        return Scope(nullptr);
    }
    DisplayList::Command command;
    command.kind = DisplayList::Kind::PushOpacity;
    command.opacity = alpha;
    impl_->list.push(command);
    impl_->open_scopes.push_back(DisplayList::Kind::PushOpacity);
    return Scope(this);
}

Painter::Scope Painter::group(float group_opacity) {
    if (!(group_opacity >= 0.0F) || !(group_opacity <= 1.0F) ||
        !std::isfinite(group_opacity)) {
        impl_->list.mark_failed();
        return Scope(nullptr);
    }
    DisplayList::Command command;
    command.kind = DisplayList::Kind::BeginGroup;
    command.group_opacity = group_opacity;
    impl_->list.push(command);
    impl_->open_scopes.push_back(DisplayList::Kind::BeginGroup);
    return Scope(this);
}

Painter::Scope Painter::material_group(MaterialGroupId id,
                                       float merge_distance) {
    if (!id.is_valid() || !std::isfinite(merge_distance) ||
        merge_distance < 0.0F || merge_distance > 64.0F) {
        impl_->list.mark_failed();
        return Scope(nullptr);
    }
    DisplayList::Command command;
    command.kind = DisplayList::Kind::PushMaterialGroup;
    command.material_group = id;
    command.merge_distance = merge_distance;
    impl_->list.push(command);
    impl_->open_scopes.push_back(
        DisplayList::Kind::PushMaterialGroup);
    return Scope(this);
}

namespace {

// Records the pop command matching a scope push kind.
[[nodiscard]] DisplayList::Command make_pop(DisplayList::Kind push_kind) {
    DisplayList::Command command;
    switch (push_kind) {
    case DisplayList::Kind::PushClip:
        command.kind = DisplayList::Kind::PopClip;
        break;
    case DisplayList::Kind::PushTransform:
        command.kind = DisplayList::Kind::PopTransform;
        break;
    case DisplayList::Kind::PushOpacity:
        command.kind = DisplayList::Kind::PopOpacity;
        break;
    case DisplayList::Kind::BeginGroup:
        command.kind = DisplayList::Kind::EndGroup;
        break;
    case DisplayList::Kind::PushMaterialGroup:
        command.kind = DisplayList::Kind::PopMaterialGroup;
        break;
    default:
        break;
    }
    return command;
}

} // namespace

// Scope token lifetime: pops the pushed scope exactly once.

Painter::Scope::Scope(Scope&& other) noexcept : painter_(other.painter_) {
    other.painter_ = nullptr;
}

Painter::Scope& Painter::Scope::operator=(Scope&& other) noexcept {
    if (this != &other) {
        painter_ = other.painter_;
        other.painter_ = nullptr;
    }
    return *this;
}

Painter::Scope::~Scope() {
    if (painter_ == nullptr || painter_->impl_ == nullptr) {
        return;
    }
    Painter::Impl& impl = *painter_->impl_;
    // Scope tokens must not outlive the painter; within it, this token pops
    // the most recently opened scope, which is the one its push opened.
    if (impl.open_scopes.empty()) {
        return;
    }
    const DisplayList::Kind push_kind = impl.open_scopes.back();
    impl.open_scopes.pop_back();
    impl.list.push(make_pop(push_kind));
}

// --- Finish ------------------------------------------------------------------

Result<RenderFrame> Painter::finish(const RenderFrameInfo& info) {
    if (impl_->list.is_failed()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Painter::finish: a recorded operation had invalid input"));
    }
    if (!impl_->open_scopes.empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Painter::finish: open scope tokens outlive the recording"));
    }
    if (!impl_->list.is_balanced()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Painter::finish: unbalanced scope commands"));
    }
    if (!info.surface.is_valid()) {
        return std::unexpected(record_error(
            "finish", "a nonzero surface identity is required"));
    }
    if (!info.logical_size.is_valid() || info.logical_size.is_empty()) {
        return std::unexpected(record_error(
            "finish", "logical size must be valid and nonempty"));
    }
    if (!info.scale.is_valid()) {
        return std::unexpected(record_error("finish", "invalid scale"));
    }
    if (info.pixel_size.is_empty()) {
        return std::unexpected(record_error(
            "finish", "pixel size must be nonempty"));
    }
    const Result<PixelSize> converted =
        to_pixel_size(info.logical_size, info.scale);
    if (!converted.has_value() || *converted != info.pixel_size) {
        return std::unexpected(record_error(
            "finish",
            "pixel size does not match the checked logical conversion"));
    }
    if (info.scene_generation == 0) {
        return std::unexpected(record_error(
            "finish", "scene generation counts from one"));
    }
    if (info.text_system == nullptr && list_has_text(impl_->list)) {
        return std::unexpected(record_error(
            "finish",
            "text draws require the frame's TextSystem lease"));
    }
    return RenderFrame::recorded(std::move(impl_->list), info);
}

} // namespace fluido
