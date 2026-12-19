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

    # Defined dynamic symbols, demangled.
    listing = run(["nm", "-D", "-C", "--defined-only", library])
    strong: list[str] = []
    weak: list[str] = []
    for line in listing.splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        symbol_type, name = parts[1], parts[2]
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
