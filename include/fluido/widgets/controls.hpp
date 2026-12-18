// Port of widgets/checkbox.rs: checkbox and radio button, image.rs, and
// toggle.rs, in one batch of small controls.

#pragma once

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/press.hpp>
#include <fluido/widgets/thumb.hpp>

namespace fluido {

/// A box that is checked or not, with a label.
class Checkbox : public Widget {
  public:
    /// Creates a checkbox for `on`.
    Checkbox(bool& on, std::string_view label);

    Response ui(Ui& ui) override;

  private:
    bool* on_;
    std::string_view label_;
};

/// One choice of a group. Usually added with `Ui::radio`, which handles the
/// group value.
class Radio : public Widget {
  public:
    /// Creates a radio button that shows as selected or not.
    Radio(bool selected, std::string_view label);

    Response ui(Ui& ui) override;

  private:
    bool selected_;
    std::string_view label_;
};

/// Adds a radio button that sets `value` to `this_value` when clicked. Port
/// of the `radio` method of upstream's `Ui` impl in widgets/checkbox.rs.
template <typename T>
Response Ui::radio(T* value, const T& this_value, std::string_view label) {
    Radio radio(*value == this_value, label);
    Response r = this->add(radio);
    if (r.clicked) {
        r.changed = !(*value == this_value);
        *value = this_value;
    }
    return r;
}

/// An image added with `Context::add_image`.
class ImageWidget : public Widget {
  public:
    /// Creates an image widget of `size` points.
    ImageWidget(ImageId id, const Vec2& size);
    /// Rounds the corners.
    ImageWidget& set_corner(const Corner& corner);

    Response ui(Ui& ui) override;

  private:
    ImageId id_;
    Vec2 size_;
    Corner corner_ = Corner::radius_of(0.0f);
};

/// On and off.
class Toggle : public Widget {
  public:
    /// Creates a switch for `on`.
    explicit Toggle(bool& on);
    /// Shows `label` before the switch. In a vertical layout the row then
    /// takes the full width, with the switch at the end.
    Toggle& set_label(std::string_view label);
    /// Sets the color when on. The default is green.
    Toggle& set_tint(Color color);
    /// Scales the switch.
    Toggle& set_scale(float scale);

    Response ui(Ui& ui) override;

  private:
    bool* on_;
    std::string_view label_;
    Color tint_ = Color::GREEN();
    float scale_ = 1.0f;
};

}  // namespace fluido
