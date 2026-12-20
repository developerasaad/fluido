#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

"""Shared-library export contract check (IMPLEMENTATION.txt 7.3).

Verifies on the built libfluido.so that:
  - the expected FLUIDO_API functions are dynamically exported (strong
    defined symbols), and no unexpected strong fluido:: symbol is exported
    (private symbols must stay hidden);
  - the library carries the versioned SONAME libfluido.so.<major>.

Exit codes: 0 = contract satisfied, 1 = violations or usage error.
"""

from __future__ import annotations

import subprocess
import sys

# Demangled signatures of the exported surface (matched by prefix). The
# graphics block is the Phase 2 surface; the seam entries are the
# designated private test seams of ARCHITECTURE.txt section 2 (the CPU-side
# graphics tests link the shared library through them).
EXPECTED_EXPORTS = (
    "fluido::to_pixel_size(",
    "fluido::to_logical_size(",
    "fluido::Transform::rotation(",
    "fluido::Transform::inverted(",
    "fluido::Color::from_srgb8(",
    "fluido::Color::from_srgb8_premultiplied(",
    "fluido::Color::to_srgb8(",
    "fluido::Path::move_to(",
    "fluido::Path::line_to(",
    "fluido::Path::quadratic_to(",
    "fluido::Path::cubic_to(",
    "fluido::Path::close(",
    "fluido::Path::is_valid(",
    "fluido::Path::bounds(",
    "fluido::Shape::rectangle(",
    "fluido::Shape::rounded_rect(",
    "fluido::Shape::ellipse(",
    "fluido::Shape::is_valid(",
    "fluido::ImagePixels::validate(",
    "fluido::Painter::Painter(",
    "fluido::Painter::~Painter(",
    "fluido::Painter::operator=(",
    "fluido::Painter::fill_rect(",
    "fluido::Painter::fill_rounded_rect(",
    "fluido::Painter::fill_ellipse(",
    "fluido::Painter::fill_path(",
    "fluido::Painter::stroke_path(",
    "fluido::Painter::draw_material(",
    "fluido::Painter::draw_image(",
    "fluido::Painter::clip(",
    "fluido::Painter::transform(",
    "fluido::Painter::opacity(",
    "fluido::Painter::group(",
    "fluido::Painter::finish(",
    "fluido::Painter::Scope::Scope(",
    "fluido::Painter::Scope::~Scope(",
    "fluido::Painter::Scope::operator=(",
    "fluido::RenderFrame::RenderFrame(",
    "fluido::RenderFrame::~RenderFrame(",
    "fluido::RenderFrame::operator=(",
    "fluido::RenderFrame::surface(",
    "fluido::RenderFrame::scene_generation(",
    "fluido::RenderFrame::timestamp(",
    "fluido::RenderFrame::logical_size(",
    "fluido::RenderFrame::pixel_size(",
    "fluido::RenderFrame::scale(",
    "fluido::RenderFrame::full_damage(",
    "fluido::RenderFrame::display_list(",
    "fluido::RenderTarget::RenderTarget(",
    "fluido::RenderTarget::~RenderTarget(",
    "fluido::RenderTarget::operator=(",
    "fluido::RenderTarget::metadata(",
    "fluido::Renderer::create(",
    "fluido::Renderer::~Renderer(",
    "fluido::Renderer::device_generation(",
    "fluido::Renderer::create_target(",
    "fluido::Renderer::create_image(",
    "fluido::Renderer::release_image(",
    "fluido::Renderer::render(",
    "fluido::Renderer::read_pixels(",
    "fluido::Renderer::read_luminance(",
    "fluido::Painter::material_group(",
    "fluido::Color::relative_luminance(",
    "fluido::Color::contrast_ratio(",
    "fluido::Material::is_valid(",
    "fluido::Material::effect_reach(",
    "fluido::evaluate_spring(",
    "fluido::Spring::step(",
    "fluido::DurationCurve::evaluate(",
    "fluido::AnimationSpec::spring(",
    "fluido::AnimationSpec::duration(",
    "fluido::AnimationSpec::immediate(",
    "fluido::AnimationSpec::is_valid(",
    "fluido::motion::immediate(",
    "fluido::motion::responsive(",
    "fluido::motion::standard(",
    "fluido::motion::emphasized(",
    "fluido::motion::settle(",
    "fluido::motion::hover_in(",
    "fluido::motion::hover_out(",
    "fluido::motion::fade_in(",
    "fluido::motion::fade_out(",
    "fluido::motion::material_change(",
    "fluido::motion::appearance_change(",
    "fluido::motion::focus_introduction(",
    "fluido::motion::reduced_feedback(",
    "fluido::Timeline::Timeline(",
    "fluido::Timeline::~Timeline(",
    "fluido::Timeline::operator=(",
    "fluido::Timeline::track(",
    "fluido::Timeline::untrack(",
    "fluido::Timeline::untrack_target(",
    "fluido::Timeline::set_target(",
    "fluido::Timeline::advance(",
    "fluido::Timeline::state(",
    "fluido::Timeline::is_animating(",
    "fluido::Timeline::has_active_channels(",
    "fluido::Timeline::next_deadline(",
    "fluido::Timeline::take_completions(",
    "fluido::AnimationTransaction::set_default_spec(",
    "fluido::AnimationTransaction::change(",
    "fluido::AnimationTransaction::empty(",
    "fluido::AnimationTransaction::clear(",
    "fluido::AnimationTransaction::commit(",
    "fluido::TextStyle::nominal_metrics(",
    "fluido::AppearancePreferences::is_valid(",
    "fluido::AppearanceSnapshot::resolve(",
    "fluido::AppearanceSnapshot::text_style(",
    "fluido::AppearanceSnapshot::material_for(",
    "fluido::AppearanceSnapshot::frost_quiet(",
    "fluido::AppearanceSnapshot::frost_panel(",
    "fluido::AppearanceSnapshot::glass_functional(",
    "fluido::AppearanceSnapshot::glass_interactive(",
    "fluido::operator==(fluido::AppearanceSnapshot",
    "fluido::DisplayList::command_bounds(",
    "fluido::build_render_plan(",
    "fluido::rasterize_region(",
    "fluido::flatten_path(",
    "fluido::stroke_outline(",
    "fluido::compute_scene_damage(",
    "fluido::DamageRegion::clamped_rects(",
    "fluido::DamageRegion::bounding_rect(",
    "fluido::DamageRegion::pixel_count(",
    "fluido::DisplayList::is_balanced(",

    "fluido::InputEvent::is_valid(",
    "fluido::InputEvent::kind_label(",
    "fluido::TextLayout::TextLayout(",
    "fluido::TextLayout::~TextLayout(",
    "fluido::TextLayout::operator=(",
    "fluido::TextLayout::is_valid(",
    "fluido::TextLayout::metrics(",
    "fluido::TextLayout::line_count(",
    "fluido::TextLayout::line(",
    "fluido::TextLayout::glyphs(",
    "fluido::TextLayout::text_length(",
    "fluido::TextLayout::caret(",
    "fluido::TextLayout::byte_at(",
    "fluido::TextLayout::direction(",
    "fluido::operator==(fluido::TextLayout",
    "fluido::operator!=(fluido::TextLayout",
    "fluido::TextSystem::create(",
    "fluido::TextSystem::~TextSystem(",
    "fluido::TextSystem::layout(",
    "fluido::TextSystem::font_metrics(",
    "fluido::TextSystem::rasterize_glyph(",
    "fluido::TextSystem::default_face_identity(",
    "fluido::text::finalize_process_fonts(",
    "fluido::Painter::draw_text(",
    "fluido::RenderFrame::text_system(",
    "fluido::View::~View(",
    "fluido::View::id(",
    "fluido::View::parent(",
    "fluido::View::bounds(",
    "fluido::View::surface_id(",
    "fluido::View::set_layout(",
    "fluido::View::set_enabled(",
    "fluido::View::set_visibility(",
    "fluido::View::set_transform(",
    "fluido::View::set_opacity(",
    "fluido::View::interaction_state(",
    "fluido::View::content_baseline(",
    "fluido::View::invalidate_layout(",
    "fluido::View::invalidate_paint(",
                        "fluido::Container::Container(",
    "fluido::View::View(",
    "fluido::View::arrange(",
    "fluido::View::on_event(",
    "fluido::View::on_attach(",
    "fluido::View::on_detach(",
    "fluido::Container::on_child_added(",
    "fluido::Container::on_child_removed(",
    "fluido::Container::note_child_changes(",
    "fluido::ViewTree::ViewTree(",
    "fluido::ViewTree::~ViewTree(",
    "fluido::ViewTree::set_root(",
    "fluido::ViewTree::take_root(",
    "fluido::ViewTree::find(",
    "fluido::ViewTree::begin_deferral(",
    "fluido::ViewTree::end_deferral(",
    "fluido::ViewTree::defer_add(",
    "fluido::ViewTree::defer_remove(",
    "fluido::ViewTree::process_pending(",
    "fluido::ViewTree::attach_now(",
    "fluido::ViewTree::remove_now(",
    "fluido::ViewTree::run_layout(",
    "fluido::ViewTree::settle_layout(",
    "fluido::ViewTree::invalidate_all_layout(",
    "fluido::ViewTree::invalidate_all_paint(",
    "fluido::ViewTree::set_surface(",
    "fluido::ViewTree::effective_local_transform(",
    "fluido::ViewTree::presentation_placement(",
    "fluido::FocusScope::set_focus(",
    "fluido::FocusScope::focus_next(",
    "fluido::FocusScope::focus_previous(",
    "fluido::FocusScope::validate(",
    "fluido::Constraints::unbounded(",
    "fluido::Constraints::narrowed(",
    "fluido::Constraints::inset(",
    "fluido::LayoutProperties::is_valid(",
    "fluido::operator==(fluido::Constraints",
    "fluido::Container::measure(",
    "fluido::Container::arrange(",
    "fluido::Container::paint(",
    "fluido::Constraints::is_valid(",
    "fluido::View::is_effectively_visible(",
    "fluido::InputRouter::dispatch(",
    "fluido::InputRouter::recompute_hover(",
    "fluido::Container::add(",
    "fluido::Container::take(",
    "fluido::Container::remove(",
    "fluido::Container::children(",
                "fluido::LayoutContext::LayoutContext(",
    "fluido::LayoutContext::measure_child(",
    "fluido::LayoutContext::arrange_child(",
    "fluido::LayoutContext::direction(",
    "fluido::LayoutContext::scale(",
    "fluido::LayoutContext::text_system(",
    "fluido::LayoutContext::appearance(",
    "fluido::normalized_padding(",
    "fluido::Stack::Stack(",
    "fluido::Stack::set_spacing(",
    "fluido::Stack::set_padding(",
    "fluido::Stack::axis(",
    "fluido::Stack::spacing(",
    "fluido::Stack::padding(",
    "fluido::Stack::measure(",
    "fluido::Stack::arrange(",
    "fluido::Stack::paint(",
    "fluido::Overlay::Overlay(",
    "fluido::Overlay::measure(",
    "fluido::Overlay::arrange(",
    "fluido::Overlay::paint(",
    "fluido::Label::Label(",
    "fluido::Label::~Label(",
    "fluido::Label::set_text(",
    "fluido::Label::set_text_role(",
    "fluido::Label::text(",
    "fluido::Label::text_role(",
    "fluido::Label::measure(",
    "fluido::Label::arrange(",
    "fluido::Label::paint(",
    "fluido::Label::content_baseline(",
    "fluido::Panel::Panel(",
    "fluido::Panel::set_surface_role(",
    "fluido::Panel::surface_role(",
    "fluido::Panel::measure(",
    "fluido::Panel::arrange(",
    "fluido::Panel::paint(",
    "fluido::Divider::Divider(",
    "fluido::Divider::axis(",
    "fluido::Divider::measure(",
    "fluido::Divider::paint(",
    "fluido::Runtime::create(",
    "fluido::Runtime::~Runtime(",
    "fluido::Runtime::create_surface(",
    "fluido::Runtime::find_surface(",
    "fluido::Runtime::destroy_surface(",
    "fluido::Runtime::text_system(",
    "fluido::Runtime::renderer(",
    "fluido::Runtime::post(",
    "fluido::Runtime::run_posts(",
    "fluido::Runtime::close(",
    "fluido::Runtime::options(",
    "fluido::Runtime::surface_count(",
    "fluido::Runtime::pending_posts(",
    "fluido::Surface::~Surface(",
    "fluido::Surface::set_root(",
    "fluido::Surface::root(",
    "fluido::Surface::find_view(",
    "fluido::Surface::resize(",
    "fluido::Surface::metrics(",
    "fluido::Surface::appearance(",
    "fluido::Surface::set_appearance(",
    "fluido::Surface::dispatch(",
    "fluido::Surface::animate(",
    "fluido::Surface::prepare_frame(",
    "fluido::Surface::complete_frame(",
    "fluido::Surface::schedule(",
    "fluido::Surface::has_outstanding_frame(",
    "fluido::Surface::rendered_scene_generation(",
            "fluido::Frame::Frame(",
    "fluido::Frame::operator=(",
    "fluido::Frame::~Frame(",
    "fluido::Frame::render_frame(",
    "fluido::HeadlessHost::create(",
    "fluido::HeadlessHost::~HeadlessHost(",
    "fluido::HeadlessHost::runtime(",
    "fluido::HeadlessHost::create_surface(",
    "fluido::HeadlessHost::find_surface(",
    "fluido::HeadlessHost::destroy_surface(",
    "fluido::HeadlessHost::now(",
    "fluido::HeadlessHost::advance_time(",
    "fluido::HeadlessHost::frame_step(",
    "fluido::HeadlessHost::dispatch(",
    "fluido::HeadlessHost::step_frame(",
    "fluido::HeadlessHost::step_all_frames(",
    "fluido::HeadlessHost::settle(",
    "fluido::SemanticSnapshotBuilder::build(",
    "fluido::operator==(fluido::SemanticSnapshot",
    "fluido::HeadlessHost::capture(",
    "fluido::TextBuffer::TextBuffer(",
    "fluido::TextBuffer::TextBuffer(fluido::TextBuffer&&",
    "fluido::TextBuffer::operator=(fluido::TextBuffer&&",
    "fluido::TextBuffer::~TextBuffer(",
    "fluido::TextBuffer::text(",
    "fluido::TextBuffer::length(",
    "fluido::TextBuffer::set_text(",
    "fluido::TextBuffer::content_revision(",
    "fluido::TextBuffer::state_revision(",
    "fluido::TextBuffer::is_valid_offset(",
    "fluido::TextBuffer::is_grapheme_boundary(",
    "fluido::TextBuffer::next_grapheme(",
    "fluido::TextBuffer::previous_grapheme(",
    "fluido::TextBuffer::next_word(",
    "fluido::TextBuffer::previous_word(",
    "fluido::TextBuffer::selection_start(",
    "fluido::TextBuffer::selection_end(",
    "fluido::TextBuffer::caret(",
    "fluido::TextBuffer::anchor(",
    "fluido::TextBuffer::set_selection(",
    "fluido::TextBuffer::set_caret(",
    "fluido::TextBuffer::select_all(",
    "fluido::TextBuffer::insert_text(",
    "fluido::TextBuffer::delete_range(",
    "fluido::TextBuffer::replace_range(",
    "fluido::TextBuffer::insert_at_caret(",
    "fluido::TextBuffer::delete_backward(",
    "fluido::TextBuffer::delete_forward(",
    "fluido::TextBuffer::delete_word_backward(",
    "fluido::TextBuffer::delete_word_forward(",
    "fluido::TextBuffer::can_undo(",
    "fluido::TextBuffer::can_redo(",
    "fluido::TextBuffer::undo(",
    "fluido::TextBuffer::redo(",
    "fluido::TextBuffer::undo_depth(",
    "fluido::TextBuffer::has_composition(",
    "fluido::TextBuffer::composition(",
    "fluido::TextBuffer::cancel_composition(",
    "fluido::TextBuffer::apply_ime_update(",
    "fluido::TextBuffer::display_text(",
    "fluido::TextBuffer::surrounding_text(",
    "fluido::TextBuffer::codepoint_index(",
    "fluido::TextBuffer::byte_offset_of(",
    "fluido::TextBuffer::set_content_purpose(",
    "fluido::TextBuffer::content_purpose(",
    "fluido::TextBuffer::set_content_hints(",
    "fluido::TextBuffer::content_hints(",
    "fluido::TextBuffer::set_sensitive(",
    "fluido::TextBuffer::is_sensitive(",
    "fluido::TextBuffer::set_single_line(",
    "fluido::TextBuffer::is_single_line(",
    "fluido::TextBuffer::masked_text(",
    "fluido::SemanticNode::operator==(",
    "fluido::SemanticNode::operator!=(",
    "fluido::SemanticSnapshot::find(",
    "fluido::SemanticSnapshot::focused_id(",
    "fluido::operator==(fluido::SemanticSnapshot",
    "fluido::operator!=(fluido::SemanticSnapshot",
    "fluido::compute_semantic_delta(",
    "fluido::View::set_accessibility(",
    "fluido::View::editing_model(",
    "fluido::View::editing_caret_rect(",
    "fluido::View::on_accessibility_action(",
    "fluido::View::describe_accessibility(",
    "fluido::View::invalidate_accessibility(",
    "fluido::Label::describe_accessibility(",
    "fluido::Surface::dispatch_accessibility(",
    "fluido::Surface::semantic_snapshot(",
    "fluido::HeadlessHost::set_clipboard_text(",
    "fluido::HeadlessHost::clipboard_text(",
    "fluido::HeadlessHost::ime_update(",
    "fluido::HeadlessHost::ime_state_published(",
    "fluido::HeadlessHost::last_ime_enabled(",
    "fluido::HeadlessHost::last_ime_purpose(",
    "fluido::HeadlessHost::last_ime_caret_rect(",
    "fluido::HeadlessHost::last_ime_surrounding(",
    "fluido::HeadlessHost::semantic_publication_count(",
)


def run(command: list[str]) -> str:
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"{' '.join(command)} failed: {result.stderr}")
    return result.stdout


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: exports_check.py <libfluido.so path>", file=sys.stderr)
        return 1
    library = sys.argv[1]

    # Defined dynamic symbols, demangled; the [abi:cxx11] tag the
    # demangler inserts for std::string returns is normalized out so the
    # expected prefixes match either spelling.
    listing = run(["nm", "-D", "-C", "--defined-only", library])
    strong: list[str] = []
    weak: list[str] = []
    for line in listing.splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        symbol_type, name = parts[1], parts[2]
        name = name.replace("[abi:cxx11]", "")
        if symbol_type in ("T", "t", "D", "d", "B", "b"):
            strong.append(name)
        elif symbol_type in ("W", "w", "V", "v"):
            weak.append(name)

    unexpected = [
        name for name in strong
        if name.startswith("fluido::")
        and not any(name.startswith(prefix) for prefix in EXPECTED_EXPORTS)
    ]
    missing = [
        prefix for prefix in EXPECTED_EXPORTS
        if not any(name.startswith(prefix) for name in strong)
    ]

    violations = []
    if missing:
        violations.append(f"missing exported functions: {missing}")
    if unexpected:
        violations.append(
            f"unexpected strong fluido:: exports (private symbols must be "
            f"hidden): {unexpected}")

    # Versioned SONAME.
    dynamic = run(["readelf", "-d", library])
    soname = None
    for line in dynamic.splitlines():
        stripped = line.strip()
        if "(SONAME)" in stripped:
            soname = stripped.split("Library soname:")[-1].strip("[] ")
            break
    if soname != "libfluido.so.0":
        violations.append(f"SONAME is {soname!r}, expected 'libfluido.so.0'")

    if violations:
        print(f"exports_check: {len(violations)} violation(s) on {library}")
        for item in violations:
            print(f"  - {item}")
        return 1

    print(f"exports_check: {len(EXPECTED_EXPORTS)} exported function(s), "
          f"SONAME {soname}, {len(weak)} weak inline symbol(s) (contract "
          f"satisfied)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
