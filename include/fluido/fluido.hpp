// Fluido: a native C++ UI toolkit with a custom GPU renderer and an
// immediate-mode API, based on rust-glass.
//
// This umbrella header pulls in the whole public API. Granular headers under
// include/fluido/ carry the same names and can be included on their own.
//
// The application host (app.hpp) and the headless renderer (headless.hpp)
// land with their milestones; see TASKS.md.

#pragma once

#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/id.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>
#include <fluido/ui.hpp>

#include <fluido/widgets/button.hpp>
#include <fluido/widgets/color_picker.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/dialog.hpp>
#include <fluido/widgets/drag_drop.hpp>
#include <fluido/widgets/list.hpp>
#include <fluido/widgets/menu.hpp>
#include <fluido/widgets/panel.hpp>
#include <fluido/widgets/popup.hpp>
#include <fluido/widgets/press.hpp>
#include <fluido/widgets/scroll.hpp>
#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/tab_bar.hpp>
#include <fluido/widgets/text_edit.hpp>
#include <fluido/widgets/thumb.hpp>
#include <fluido/widgets/window.hpp>
