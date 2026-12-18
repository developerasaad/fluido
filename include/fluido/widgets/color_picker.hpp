// Port of widgets/color_picker.rs: a color swatch that opens a picker.

#pragma once

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>
#include <fluido/ui.hpp>

namespace fluido {

/// A color swatch that opens a picker when clicked.
class ColorPicker : public Widget {
  public:
    /// Creates a picker that edits `color`.
    explicit ColorPicker(Color* color);

    Response ui(Ui& ui) override;

  private:
    Color* color_;
};

}  // namespace fluido
