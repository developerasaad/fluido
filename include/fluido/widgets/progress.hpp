// Port of widgets/progress.rs: progress bar, gauge and spinner.

#pragma once

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/press.hpp>

#include <optional>
#include <string_view>

namespace fluido {

/// A bar filled to a value from 0 to 1.
class ProgressBar : public Widget {
  public:
    /// Creates a bar filled to `value`, from 0 to 1.
    explicit ProgressBar(float value);

    /// Sets the height in points. The default is 6.
    ProgressBar& set_height(float height);
    /// Sets the fill color. The default is the theme accent.
    ProgressBar& set_tint(Color color);
    /// Sets the color of the unfilled track. The default is the strong
    /// fill of the surface below.
    ProgressBar& set_track(Color color);

    Response ui(Ui& ui) override;

  private:
    float value_;
    float height_ = 6.0f;
    std::optional<Color> tint_;
    std::optional<Color> track_;
};

/// A ring filled to a value from 0 to 1, with a label inside.
class Gauge : public Widget {
  public:
    /// Creates a ring filled to `value`, from 0 to 1.
    Gauge(float value, std::string_view label);

    /// Sets the diameter in points. The default is 64.
    Gauge& set_size(float size);
    /// Sets the fill color. The default is green.
    Gauge& set_tint(Color color);
    /// Sets the width of the ring in points. The default is 11 percent of
    /// the diameter.
    Gauge& set_thickness(float thickness);
    /// Sets the largest font size of the label in points. The default is
    /// 22 percent of the diameter. Labels that do not fit are drawn
    /// smaller.
    Gauge& set_label_size(float size);
    /// Sets the space kept between the label and the inside of the ring, in
    /// points. The default is 9 percent of the diameter.
    Gauge& set_label_padding(float padding);

    Response ui(Ui& ui) override;

  private:
    float value_;
    float size_ = 64.0f;
    std::string_view label_;
    Color tint_ = Color::GREEN();
    std::optional<float> thickness_;
    std::optional<float> label_size_;
    std::optional<float> padding_;
};

/// Smallest label size a gauge shrinks to, in points.
inline constexpr float MIN_GAUGE_LABEL = 7.0f;

/// A spinning ring while work is in progress.
class Spinner : public Widget {
  public:
    /// Creates a spinner 24 points wide.
    Spinner();
    /// Sets the diameter in points.
    Spinner& set_size(float size);

    Response ui(Ui& ui) override;

  private:
    float size_ = 24.0f;
};

}  // namespace fluido
