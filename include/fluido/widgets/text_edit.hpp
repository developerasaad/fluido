// Port of widgets/text_edit.rs: single or multi line text fields with undo,
// selection, clipboard and input method composition.

#pragma once

#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/ui.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace fluido {

/// Single or multi line text field with undo, selection, clipboard and input
/// method composition.
class TextEdit : public Widget {
  public:
    /// Creates a one line field that edits `text`.
    explicit TextEdit(std::string* text);

    /// Shows `hint` while the field is empty.
    TextEdit& set_hint(std::string_view hint);
    /// Shows `icon` at the start of the field.
    TextEdit& set_icon(Icon icon);
    /// Hides the text behind dots.
    TextEdit& password();
    /// Makes the field `rows` lines high. Fields of more than one row wrap
    /// and accept Enter.
    TextEdit& set_rows(std::size_t rows);
    /// Sets the width. The default is the width left in the layout.
    TextEdit& set_width(float width);
    /// Magnifier icon and a clear button.
    TextEdit& search();

    Response ui(Ui& ui) override;

  private:
    std::string* text_;
    std::string_view hint_;
    std::optional<Icon> icon_;
    bool password_ = false;
    std::size_t rows_ = 1;
    std::optional<float> width_;
    bool clear_button_ = false;
};

/// Adds a one line text field.
Response text_edit(Ui& ui, std::string* text, std::string_view hint);

/// Adds a search field with a magnifier icon.
Response search_field(Ui& ui, std::string* text, std::string_view hint);

}  // namespace fluido
