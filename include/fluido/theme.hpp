// Appearance and accessibility settings shared by every widget.

#pragma once

#include <fluido/color.hpp>
#include <fluido/material.hpp>

namespace fluido {

/// Appearance and accessibility settings. Change them through
/// `Context::theme` at any time.
struct Theme {
    /// Dark appearance for content. Small glass elements still switch between
    /// light and dark on their own, depending on what is behind them.
    bool dark = false;
    /// Color of prominent buttons, selections and focus rings.
    Color accent = Color::BLUE();
    /// How tinted glass is, from 0 (clearest) to 1 (fully tinted). This is
    /// the system wide transparency setting of iOS 27. The material presets
    /// are tuned for `Theme::DEFAULT_GLASS_TINT`.
    float glass_tint = DEFAULT_GLASS_TINT();
    /// Lets small glass elements switch between light and dark with what is
    /// behind them.
    bool adaptive = true;
    /// Makes glass nearly opaque.
    bool reduce_transparency = false;
    /// Replaces bouncy springs with short, calm ones and turns off stretching.
    bool reduce_motion = false;
    /// Strengthens outlines and edges.
    bool increase_contrast = false;

    /// Material of controls and bars.
    Material regular = Material::REGULAR;
    /// Material of clear buttons over media.
    Material clear = Material::CLEAR;
    /// Material of menus, sheets, windows and panels.
    Material thick = Material::THICK;
    /// Material of a lifted slider, switch or segment thumb.
    Material lens = Material::LENS;
    /// Material of the lifted tab bar selection.
    Material blob = Material::BLOB;
    /// Material that bends the tab labels under the lifted selection.
    Material blob_labels = Material::BLOB_LABELS;

    /// Height of buttons and fields, in points.
    float control_height = 36.0f;
    /// Default gap between widgets, in points.
    float spacing = 10.0f;
    /// Font size of body text.
    float body_size = 14.0f;
    /// Font size of captions.
    float caption_size = 12.0f;
    /// Font size of headings.
    float title_size = 24.0f;

    /// The default of `glass_tint`, between clear and tinted.
    static constexpr float DEFAULT_GLASS_TINT() { return 0.35f; }

    /// (Internal) how far the tint setting is past the default, from 0 to 1.
    float tint_above_default() const {
        if (reduce_transparency) {
            return 1.0f;
        }
        const float v = (glass_tint - DEFAULT_GLASS_TINT()) / (1.0f - DEFAULT_GLASS_TINT());
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    /// (Internal) how milky the lifted tab bar selection is, from 0 to 1.
    float tab_blob_veil() const {
        if (reduce_transparency) {
            return 1.0f;
        }
        const float t = glass_tint < 0.0f ? 0.0f : (glass_tint > 1.0f ? 1.0f : glass_tint);
        return t * 0.75f;
    }

    /// Returns the color of text on the window background.
    Color text_color() const { return dark ? Color::gray(0.97f) : Color::gray(0.04f); }

    /// Returns the window background color.
    Color background_color() const { return dark ? Color::gray(0.07f) : Color::gray(0.95f); }
};

/// What a widget is drawn on. It decides the colors of labels and fills.
///
/// Read it from `Ui::surface` when you draw your own widget, so it looks
/// right on content and on glass.
struct Surface {
    /// Directly on app content, or on a glass element.
    bool is_glass_surface = false;
    /// `Content`: the content has the dark appearance. `Glass`: how dark the
    /// glass is, from 0 (light) to 1 (dark).
    float darkness_ = 0.0f;

    /// Directly on app content.
    static constexpr Surface content(bool dark) { return Surface{false, dark ? 1.0f : 0.0f}; }
    /// On a glass element of `dark` darkness, from 0 (light) to 1 (dark).
    static constexpr Surface glass(float dark) { return Surface{true, dark}; }

    /// Returns how dark the surface is, from 0 (light) to 1 (dark).
    constexpr float darkness() const { return darkness_; }
    /// Returns `true` on glass.
    constexpr bool is_glass() const { return is_glass_surface; }

    /// Returns the color of primary text.
    Color text_color() const {
        return Color::gray(0.04f).lerp(Color::gray(0.99f), darkness());
    }
    /// Returns the color of less important text.
    Color secondary_color() const {
        return Color::black(0.52f).lerp(Color::white(0.62f), darkness());
    }
    /// Returns the color of hints and disabled text.
    Color tertiary_color() const {
        return Color::black(0.30f).lerp(Color::white(0.36f), darkness());
    }
    /// Returns the fill of tracks, wells and hovered rows.
    Color fill_color() const {
        return Color::black(0.085f).lerp(Color::white(0.13f), darkness());
    }
    /// Returns a stronger fill, for selections and switches that are off.
    Color strong_fill_color() const {
        return Color::black(0.15f).lerp(Color::white(0.22f), darkness());
    }
    /// Returns the color of separator lines.
    Color separator_color() const {
        return Color::black(0.10f).lerp(Color::white(0.14f), darkness());
    }
    /// Returns the color of a thumb at rest.
    Color thumb_color() const {
        return Color::WHITE().lerp(Color::gray(0.96f), darkness());
    }
};

}  // namespace fluido
