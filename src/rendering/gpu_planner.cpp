// Port of the CPU side of gpu/mod.rs. See gpu_planner.hpp.

#include "rendering/gpu_planner.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fluido {
namespace gpu {

void add_capture(std::vector<Capture>& list, Capture c) {
    bool merged = true;
    while (merged) {
        merged = false;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].rect.grow(static_cast<float>(PAD)).intersects(c.rect)) {
                c.rect = c.rect.union_with(list[i].rect);
                c.first = std::min(c.first, list[i].first);
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(i));
                merged = true;
                break;
            }
        }
    }
    list.push_back(c);
}

std::uint32_t first_level(
    const GlassInst& g, const std::optional<std::array<float, 4>>& probe) {
    // Every lookup of the shader blurs by at least 0.45 of the radius, at the
    // rim, and only a blur under 4 / 3 pixels reads the sharp level.
    if (g.blur * 0.45f < 1.5f) {
        return 0;
    }
    // The measurement reads the sharp level for rectangles under 16 pixels.
    if (probe && std::max((*probe)[2] - (*probe)[0], (*probe)[3] - (*probe)[1]) < 16.0f) {
        return 0;
    }
    return 1;
}

std::pair<std::uint32_t, float> glass_reach(
    const GlassInst& g, const Px& b, bool probe, float ppp) {
    const float half = std::min(b.x1 - b.x0, b.y1 - b.y0) * 0.5f;
    float r = g.blur;
    if (g.light_spill > 0.0f) {
        r = std::max(r, 14.0f * ppp);
    }
    if (g.shadow > 0.0f && g.shadow_tint > 0.0f) {
        r = std::max(r, std::max(half * 1.6f, 10.0f * ppp));
    }
    if (g.dark_edge > 0.0f) {
        r = std::max(r, std::max(half * 0.85f, 6.0f * ppp));
    }
    float lod = std::ceil(std::log2(1.0f + r * 0.75f));
    if (probe) {
        lod = std::max(
            lod, std::min(
                     std::ceil(std::log2(std::max(b.x1 - b.x0, b.y1 - b.y0) / 8.0f)), 4.0f));
    }
    const std::uint32_t clamped =
        static_cast<std::uint32_t>(std::clamp(lod, 0.0f, static_cast<float>(MIPS - 1)));
    // How far the lens moves a sample away from the pixel: the outward bend,
    // the inner bend where its side flips, and the pinch, all spread by the
    // rainbow of dispersion.
    const float bend =
        (g.outer_amount + g.inner_amount + 1.6f * g.pinch) * (1.0f + std::abs(g.dispersion));
    // Four texels of the blur level: the blur chain reads a little past the
    // edge of a capture, and glass must not see what lies beyond it.
    const float reach =
        4.0f * static_cast<float>(1u << clamped) + g.inner_height * 0.8f + bend + 6.0f * ppp;
    return {clamped, reach};
}

std::optional<Px> interior(const DrawData& data, const GlassInst& g, float ppp) {
    if (g.shape_count != 1 || g.blur < HALF_BLUR || g.opacity <= 0.0f) {
        return std::nullopt;
    }
    if (g.shape_start >= data.gshapes.size()) {
        return std::nullopt;
    }
    const GShapeInst& s = data.gshapes[g.shape_start];
    const float curve =
        std::max(std::max(g.inner_height, g.outer_height), std::max(g.pinch_width, 2.0f * ppp));
    const float inset =
        curve + 8.0f * std::max(g.rim_width, 0.9f) + 4.0f * ppp
        + 0.3f * std::max(s.radius[0], s.radius[1]);
    const Px r{
        std::ceil(s.center[0] - s.half[0] + inset),
        std::ceil(s.center[1] - s.half[1] + inset),
        std::floor(s.center[0] + s.half[0] - inset),
        std::floor(s.center[1] + s.half[1] - inset)};
    if (r.x1 - r.x0 >= HALF_MIN && r.y1 - r.y0 >= HALF_MIN) {
        return r;
    }
    return std::nullopt;
}

Px glass_body(const DrawData& data, const GlassInst& g) {
    Px body = Px::NONE();
    const std::size_t start = g.shape_start;
    const std::size_t end = start + g.shape_count;
    for (std::size_t i = start; i < end && i < data.gshapes.size(); ++i) {
        const GShapeInst& s = data.gshapes[i];
        body = body.union_with(
            Px{s.center[0] - s.half[0], s.center[1] - s.half[1], s.center[0] + s.half[0],
               s.center[1] + s.half[1]});
    }
    return body;
}

Px shape_extent(const ShapeInst& s) {
    const float e = s.soft * 2.5f + s.stroke + 1.0f;
    return Px{std::min(s.rect[0], s.rect[2]) - e, std::min(s.rect[1], s.rect[3]) - e,
              std::max(s.rect[0], s.rect[2]) + e, std::max(s.rect[1], s.rect[3]) + e};
}

std::uint64_t hash_bytes(std::uint64_t h, const void* bytes, std::size_t len) {
    const auto* p = static_cast<const unsigned char*>(bytes);
    for (std::size_t i = 0; i < len; i += 4) {
        std::uint32_t v = 0;
        const std::size_t n = std::min<std::size_t>(4, len - i);
        std::memcpy(&v, p + i, n);
        h = (h ^ v) * 0x0100'0000'01b3ull;
    }
    return h;
}

void Grid::reset(const Px& screen) {
    w = static_cast<std::size_t>(std::ceil(screen.x1 / TILE));
    h = static_cast<std::size_t>(std::ceil(screen.y1 / TILE));
    cells.clear();
    cells.assign(w * h, {0, 0});
}

namespace {

/// Tiles under `r`: first and last column and row, the last ones excluded.
std::array<std::size_t, 4> grid_span(const Px& r, std::size_t w, std::size_t h, float tile) {
    const auto f = [&](float v, std::size_t n) {
        return std::min<std::size_t>(
            static_cast<std::size_t>(std::max(v / tile, 0.0f)), n);
    };
    const auto c = [&](float v, std::size_t n) {
        return std::min<std::size_t>(
            static_cast<std::size_t>(std::max(std::ceil(v / tile), 0.0f)), n);
    };
    return {f(r.x0, w), f(r.y0, h), c(r.x1, w), c(r.y1, h)};
}

}  // namespace

std::pair<std::uint8_t, std::uint8_t> Grid::query(const Px& r) const {
    const auto [x0, y0, x1, y1] = grid_span(r, w, h, TILE);
    std::pair<std::uint8_t, std::uint8_t> m{0, 0};
    for (std::size_t y = y0; y < y1; ++y) {
        for (std::size_t x = x0; x < x1; ++x) {
            const auto& c = cells[y * w + x];
            m.first = std::max(m.first, c[0]);
            m.second = std::max(m.second, c[1]);
        }
    }
    return m;
}

void Grid::mark(const Px& r, std::uint8_t v) {
    const auto [x0, y0, x1, y1] = grid_span(r, w, h, TILE);
    for (std::size_t y = y0; y < y1; ++y) {
        for (std::size_t x = x0; x < x1; ++x) {
            auto& c = cells[y * w + x];
            c[0] = std::max(c[0], v);
        }
    }
}

void Grid::shade(const Px& r, std::uint8_t v) {
    if (r.empty()) {
        return;
    }
    const auto [x0, y0, x1, y1] = grid_span(r, w, h, TILE);
    for (std::size_t y = y0; y < y1; ++y) {
        for (std::size_t x = x0; x < x1; ++x) {
            auto& c = cells[y * w + x];
            c[1] = std::max(c[1], v);
        }
    }
}

namespace {

void grow_plan(std::size_t n, Plan& plan) {
    while (plan.passes.size() <= n) {
        Pass p;
        if (!plan.spare.empty()) {
            p = std::move(plan.spare.back());
            plan.spare.pop_back();
        }
        plan.passes.push_back(std::move(p));
    }
    while (plan.pass_shapes.size() <= n) {
        plan.pass_shapes.emplace_back();
    }
}

}  // namespace

void plan_into(const DrawData& data, const Px& screen, Grid& grid, Plan& plan) {
    grid.reset(screen);
    for (Pass& p : plan.passes) {
        p.items.clear();
        p.glass.clear();
        plan.spare.push_back(std::move(p));
    }
    plan.passes.clear();
    plan.shapes.clear();
    for (auto& s : plan.pass_shapes) {
        s.clear();
    }
    grow_plan(0, plan);
    for (const Cmd& cmd : data.cmds) {
        if (const auto* shapes_cmd = std::get_if<Cmd::Shapes>(&cmd.data)) {
            const std::size_t start = shapes_cmd->start;
            const std::size_t end = shapes_cmd->end;
            for (std::size_t i = start; i < end && i < data.shapes.size(); ++i) {
                const ShapeInst& s = data.shapes[i];
                const Px r =
                    shape_extent(s).intersect(Px::make(s.clip)).intersect(screen);
                if (r.empty()) {
                    continue;
                }
                const auto [drawn, shade] = grid.query(r);
                const std::uint8_t level = static_cast<std::uint8_t>(
                    std::max<std::uint32_t>(drawn > 0 ? drawn - 1 : 0, shade));
                grid.mark(r, static_cast<std::uint8_t>(level + 1));
                grow_plan(level, plan);
                std::vector<ShapeInst>& list = plan.pass_shapes[level];
                const std::uint32_t at = static_cast<std::uint32_t>(list.size());
                list.push_back(s);
                Pass& pass = plan.passes[level];
                if (!pass.items.empty()) {
                    if (auto* run = std::get_if<Item::Shapes>(&pass.items.back().data)) {
                        if (run->image == shapes_cmd->image) {
                            run->end = at + 1;
                            continue;
                        }
                    }
                }
                pass.items.push_back(
                    Item{Item::Shapes{at, at + 1, shapes_cmd->image}});
            }
        } else if (const auto* glass_cmd = std::get_if<Cmd::GlassCmd>(&cmd.data)) {
            const std::uint32_t index = glass_cmd->index;
            if (index >= data.glasses.size()) {
                continue;
            }
            const GlassInst& g = data.glasses[index];
            const Px body = glass_body(data, g);
            const Px clip = Px::make(g.clip).intersect(screen);
            const Px b = body.grow(1.0f).intersect(clip);
            const Px drawn = Px::make(g.bounds).intersect(clip);
            if (b.empty() || drawn.empty()) {
                continue;
            }
            const auto [drawn_level, shade] = grid.query(b);
            const std::uint8_t level = std::min<std::uint8_t>(
                std::max(std::max(drawn_level, shade), std::uint8_t{1}),
                static_cast<std::uint8_t>(MAX_PASSES - 1));
            // Later shapes stay on top of the visible part of the shadow.
            Px sh = body.grow(g.shadow_radius * 0.55f);
            sh.y1 += g.shadow_y;
            grid.shade(sh.intersect(clip), level);
            grid.mark(b, static_cast<std::uint8_t>(level + 1));
            grow_plan(level, plan);
            Pass& pass = plan.passes[level];
            pass.items.push_back(Item{Item::Glass{index}});
            const auto [lod, reach] =
                glass_reach(g, b, glass_cmd->probe != 0xFFFFFFFFu, data.ppp);
            const Px reads = b.grow(reach).intersect(screen);
            std::optional<std::array<float, 4>> probe_rect;
            if (glass_cmd->probe < data.probes.size()) {
                probe_rect = data.probes[glass_cmd->probe].second;
            }
            const std::uint32_t first = first_level(g, probe_rect);
            pass.glass.push_back(
                GlassUse{index, glass_cmd->probe, drawn, reads, lod, first});
        }
    }
    for (std::size_t p = 0; p < plan.passes.size() && p < plan.pass_shapes.size(); ++p) {
        Pass& pass = plan.passes[p];
        const std::uint32_t base = static_cast<std::uint32_t>(plan.shapes.size());
        for (const ShapeInst& s : plan.pass_shapes[p]) {
            plan.shapes.push_back(s);
        }
        for (Item& i : pass.items) {
            if (auto* run = std::get_if<Item::Shapes>(&i.data)) {
                run->start += base;
                run->end += base;
            }
        }
    }
}

Plan plan_passes(const DrawData& data, const Px& screen, Grid& grid) {
    Plan plan;
    plan_into(data, screen, grid, plan);
    return plan;
}

std::optional<Px> Damage::find(const DrawData& data, const Plan& plan, const Px& screen) {
    const std::size_t w =
        static_cast<std::size_t>(std::ceil(screen.x1 / DAMAGE_TILE));
    const std::size_t h =
        static_cast<std::size_t>(std::ceil(screen.y1 / DAMAGE_TILE));
    if (w != this->w || h != this->h) {
        this->w = w;
        this->h = h;
        valid = false;
    }
    std::uint64_t gh = hash_struct(0, data.clear);
    gh = hash_struct(gh, data.light);
    gh = hash_struct(gh, data.ppp);
    if (gh != globals) {
        globals = gh;
        valid = false;
    }
    tiles.clear();
    tiles.assign(w * h, 0);
    masks.clear();
    for (const MaskInst& m : data.masks) {
        const std::uint64_t parent = m.parent == 0 ? 0 : masks[m.parent - 1];
        masks.push_back(hash_struct(parent ^ 0xcbf2'9ce4'8422'2325ull, m));
    }
    const auto mask_of = [&](std::uint32_t i) {
        return i == 0 ? 0 : (i - 1 < masks.size() ? masks[i - 1] : 1);
    };
    inputs.clear();
    dirty.clear();
    looks.clear();
    moved.clear();
    for (std::size_t level = 0; level < plan.passes.size(); ++level) {
        const Pass& pass = plan.passes[level];
        // What the glass of this pass reads: the passes before it.
        looks.clear();
        for (const GlassUse& u : pass.glass) {
            if (u.index >= data.glasses.size()) {
                continue;
            }
            const GlassInst& g = data.glasses[u.index];
            std::uint64_t look = hash_struct(mask_of(g.mask), g);
            const std::size_t start = g.shape_start;
            const std::size_t end = start + g.shape_count;
            for (std::size_t i = start; i < end && i < data.gshapes.size(); ++i) {
                look = hash_struct(look, data.gshapes[i]);
            }
            // Hash of the tiles under `reads` as they are now.
            const auto [x0, y0, x1, y1] = grid_span(u.reads, this->w, this->h, DAMAGE_TILE);
            std::array<std::uint32_t, 4> span{
                static_cast<std::uint32_t>(x0), static_cast<std::uint32_t>(y0),
                static_cast<std::uint32_t>(x1), static_cast<std::uint32_t>(y1)};
            std::uint64_t input = hash_struct(0, span);
            for (std::size_t y = y0; y < y1; ++y) {
                for (std::size_t x = x0; x < x1; ++x) {
                    input = (input ^ tiles[y * this->w + x]) * 0x0100'0000'01b3ull;
                }
            }
            const std::tuple<std::uint64_t, std::uint64_t, std::uint32_t> key{
                look, input, static_cast<std::uint32_t>(level)};
            const std::size_t i = inputs.size();
            bool again = !valid || i >= prev_inputs.size() || prev_inputs[i] != key;
            if (!again) {
                for (const Px& m : moved) {
                    if (m.intersects(u.reads)) {
                        again = true;
                        break;
                    }
                }
            }
            dirty.push_back(again);
            inputs.push_back(key);
            looks.push_back(look);
        }
        const std::size_t first = dirty.size() - pass.glass.size();
        for (std::size_t k = 0; k < pass.glass.size(); ++k) {
            if (dirty[first + k]) {
                moved.push_back(pass.glass[k].drawn);
            }
        }
        std::size_t k = 0;
        for (const Item& item : pass.items) {
            if (const auto* run = std::get_if<Item::Shapes>(&item.data)) {
                for (std::size_t i = run->start; i < run->end && i < plan.shapes.size(); ++i) {
                    const ShapeInst& s = plan.shapes[i];
                    const Px r = shape_extent(s)
                                     .intersect(Px::make(s.clip))
                                     .intersect(screen);
                    if (!r.empty()) {
                        const std::uint64_t item_hash =
                            hash_struct(mask_of(s.mask) ^ static_cast<std::uint64_t>(run->image.value), s);
                        const auto [x0, y0, x1, y1] =
                            grid_span(r, this->w, this->h, DAMAGE_TILE);
                        for (std::size_t y = y0; y < y1; ++y) {
                            for (std::size_t x = x0; x < x1; ++x) {
                                std::uint64_t& t = tiles[y * this->w + x];
                                t = std::rotl(t, 7) ^ item_hash;
                                t *= 0x9e37'79b9'7f4a'7c15ull;
                            }
                        }
                    }
                }
            } else if (const auto* glass_item = std::get_if<Item::Glass>(&item.data)) {
                (void)glass_item;
                if (k < pass.glass.size()) {
                    const Px& drawn = pass.glass[k].drawn;
                    const auto [x0, y0, x1, y1] =
                        grid_span(drawn, this->w, this->h, DAMAGE_TILE);
                    for (std::size_t y = y0; y < y1; ++y) {
                        for (std::size_t x = x0; x < x1; ++x) {
                            std::uint64_t& t = tiles[y * this->w + x];
                            t = std::rotl(t, 7) ^ looks[k];
                            t *= 0x9e37'79b9'7f4a'7c15ull;
                        }
                    }
                }
                ++k;
            }
        }
    }
    std::swap(inputs, prev_inputs);
    std::swap(tiles, prev);
    this->looks = std::move(looks);
    this->moved = std::move(moved);
    if (!valid) {
        valid = true;
        return screen;
    }
    Px area = Px::NONE();
    for (std::size_t y = 0; y < h; ++y) {
        for (std::size_t x = 0; x < w; ++x) {
            if (tiles[y * w + x] != prev[y * w + x]) {
                const float fx = static_cast<float>(x) * DAMAGE_TILE;
                const float fy = static_cast<float>(y) * DAMAGE_TILE;
                area = area.union_with(Px{fx, fy, fx + DAMAGE_TILE, fy + DAMAGE_TILE});
            }
        }
    }
    // Glass that reads again needs everything it reads drawn this frame.
    std::size_t i = 0;
    for (const Pass& pass : plan.passes) {
        for (const GlassUse& u : pass.glass) {
            if (i < dirty.size() && dirty[i]) {
                area = area.union_with(u.reads).union_with(u.drawn);
            }
            ++i;
        }
    }
    if (area.empty()) {
        return std::nullopt;
    }
    return area.align(static_cast<float>(PAD)).intersect(screen);
}

std::tuple<std::uint32_t, std::uint32_t, std::vector<std::uint8_t>> halve(
    const std::uint8_t* src, std::uint32_t w, std::uint32_t h) {
    const std::uint32_t nw = std::max(w / 2, 1u);
    const std::uint32_t nh = std::max(h / 2, 1u);
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(nw) * nh * 4);
    for (std::uint32_t y = 0; y < nh; ++y) {
        for (std::uint32_t x = 0; x < nw; ++x) {
            const std::uint32_t x0 = std::min(x * 2, w - 1);
            const std::uint32_t y0 = std::min(y * 2, h - 1);
            const std::uint32_t x1 = std::min(x0 + 1, w - 1);
            const std::uint32_t y1 = std::min(y0 + 1, h - 1);
            for (int c = 0; c < 4; ++c) {
                const auto at = [&](std::uint32_t px, std::uint32_t py) {
                    return src[(static_cast<std::size_t>(py) * w + px) * 4 + c];
                };
                out.push_back(static_cast<std::uint8_t>(
                    (at(x0, y0) + at(x1, y0) + at(x0, y1) + at(x1, y1) + 2) / 4));
            }
        }
    }
    return {nw, nh, std::move(out)};
}

}  // namespace gpu
}  // namespace fluido
