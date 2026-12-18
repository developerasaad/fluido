// Port of widgets/slider.rs: slider, stepper and drag value, and
// segmented.rs: segmented control.

#pragma once

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/press.hpp>
#include <fluido/widgets/thumb.hpp>

namespace fluido {

/// Slider with a droplet thumb. While held the thumb is a clear lens, so
/// the end of the filled track stays visible under the finger.
class Slider : public Widget {
  public:
    /// Creates a slider for `value` within `[lo, hi]`.
    Slider(float* value, float lo, float hi);

    /// Snap to multiples of `s`.
    Slider& set_step(float s);
    /// Sets the width. The default is the width left, at most 420.
    Slider& set_width(float width);
    /// Enlarge track and thumb.
    Slider& set_scale(float s);
    /// Sets the color of the filled part. The default is the accent color.
    Slider& set_tint(Color color);
    /// Sets the color of the thumb at rest.
    Slider& set_thumb_color(Color color);
    /// Sets the color of the empty part of the track.
    Slider& set_track_color(Color color);

    Response ui(Ui& ui) override;

  private:
    float* value_;
    float lo_;
    float hi_;
    std::optional<float> step_;
    std::optional<float> width_;
    float scale_ = 1.0f;
    std::optional<Color> tint_;
    std::optional<Color> knob_;
    std::optional<Color> track_;
};

/// Drag left and right, or use the arrows, to change a number.
class DragValue : public Widget {
  public:
    /// Creates a field for `value`.
    explicit DragValue(float* value);

    /// Sets how much the value changes per point of pointer movement.
    DragValue& set_speed(float speed);
    /// Keeps the value within `[lo, hi]`.
    DragValue& set_range(float lo, float hi);
    /// Sets the number of decimals shown.
    DragValue& set_decimals(int decimals);
    /// Shows `suffix` after the number, such as a unit.
    DragValue& set_suffix(std::string_view suffix);

    Response ui(Ui& ui) override;

  private:
    float* value_;
    float speed_ = 0.1f;
    float lo_ = -3.402823466e38f;
    float hi_ = 3.402823466e38f;
    int decimals_ = 1;
    std::string_view suffix_;
};

/// Minus and plus buttons on one capsule.
class Stepper : public Widget {
  public:
    /// Creates a stepper that changes `value` by one within `[lo, hi]`.
    Stepper(int* value, int lo, int hi);

    Response ui(Ui& ui) override;

  private:
    int* value_;
    int lo_;
    int hi_;
};

/// Pick one of a few options. The selected label is drawn inside the thumb
/// and seen through it, so it bends and splits at the rim while the thumb
/// moves.
class Segmented : public Widget {
  public:
    /// Creates a control that sets `selected` to the index of the chosen
    /// label.
    Segmented(std::size_t* selected, const std::vector<std::string_view>& labels);

    /// Sets the width. The default fits the labels.
    Segmented& set_width(float width);
    /// Scales the whole control.
    Segmented& set_scale(float scale);
    /// Sets the color of the thumb at rest.
    Segmented& set_thumb_color(Color color);
    /// Sets the color of the track.
    Segmented& set_track_color(Color color);
    /// Segments as wide as their label instead of equal.
    Segmented& fit();

    Response ui(Ui& ui) override;

  private:
    std::size_t* selected_;
    const std::vector<std::string_view>* labels_;
    std::optional<float> width_;
    float scale_ = 1.0f;
    std::optional<Color> knob_;
    std::optional<Color> track_;
    bool fit_ = false;
};

}  // namespace fluido
