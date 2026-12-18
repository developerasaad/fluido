// Port of the CPU side of gpu/mod.rs: pass planning, capture merging,
// damage tracking and the automatic quality step. Pure logic, independent of
// Dawn, so it is testable without a GPU.
//
// A frame is split into passes. Before each pass that contains glass, the
// region behind that glass is copied from the scene and blurred into a mip
// chain, which the glass samples. Glass can therefore refract everything
// below it, including other glass. Commands that do not overlap are free to
// move to an earlier pass, so a window full of controls needs only a few.
//
// The scene texture keeps the last frame. Each frame is compared with the
// last one on a grid of tiles, and only the part that changed is drawn
// again, grown to cover every glass element that sees it. Set
// `FLUIDO_FULL_REDRAW=1` to draw every frame in full (the reference calls it
// `RUST_GLASS_FULL_REDRAW`).

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "rendering/draw_data.hpp"

#include <fluido/context.hpp>

namespace fluido {
namespace gpu {

/// Number of mip levels of the blur chain.
inline constexpr std::uint32_t MIPS = 6;
/// Captures closer than this share one texture copy.
inline constexpr std::uint32_t PAD = 32;
/// Most backdrop measurements of one frame.
inline constexpr std::uint64_t MAX_PROBES = 512;
/// Bytes per pass in the stats uniform block.
inline constexpr std::uint64_t INFO_STRIDE = 256;
/// Most passes of one frame.
inline constexpr std::uint64_t MAX_PASSES = 64;
/// Glass blurred by at least this many pixels has a smooth inside, drawn at
/// half resolution.
inline constexpr float HALF_BLUR = 6.0f;
/// The inside must be at least this large in pixels on both axes.
inline constexpr float HALF_MIN = 64.0f;
/// Shape kind of the inside of glass drawn at half resolution.
inline constexpr std::uint32_t HALF_SHAPE = 6;

/// The quality step of a `Quality`: 0 full, 1 reduced, 2 low.
inline std::uint32_t quality_step(Quality q) {
    switch (q) {
        case Quality::Auto:
        case Quality::Full: return 0;
        case Quality::Reduced: return 1;
        case Quality::Low: return 2;
    }
    return 0;
}

/// The quality in use at a step.
inline Quality quality_from_step(std::uint32_t step) {
    return step == 0   ? Quality::Full
           : step == 1 ? Quality::Reduced
                       : Quality::Low;
}

/// Frames in a row over the budget before `Quality::Auto` steps down.
inline constexpr std::uint32_t AUTO_OVER = 3;
/// Frames in a row with room to spare before it steps back up.
inline constexpr std::uint32_t AUTO_UNDER = 120;

/// The automatic quality step: follows the GPU time of frames that redraw a
/// large part of the window.
struct AutoQuality {
    std::uint32_t step = 0;
    std::uint32_t over = 0;
    std::uint32_t under = 0;

    /// Takes the time of one frame. Returns true when the step changed.
    bool feed(float ms) {
        const float budget = AUTO_BUDGET_MS;
        if (ms > budget) {
            under = 0;
            ++over;
            if (over >= AUTO_OVER && step < 2) {
                ++step;
                over = 0;
                return true;
            }
        } else if (ms * 1.8f < budget) {
            // A step up costs more than this frame did; only with room to
            // spare.
            over = 0;
            ++under;
            if (under >= AUTO_UNDER && step > 0) {
                --step;
                under = 0;
                return true;
            }
        } else {
            over = 0;
            under = 0;
        }
        return false;
    }
};

/// A rectangle in pixels.
struct Px {
    float x0 = 1e9f;
    float y0 = 1e9f;
    float x1 = -1e9f;
    float y1 = -1e9f;

    static constexpr Px NONE() { return Px{}; }
    static constexpr Px make(const std::array<float, 4>& a) {
        return Px{a[0], a[1], a[2], a[3]};
    }
    constexpr Px union_with(const Px& o) const {
        return Px{std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1),
                  std::max(y1, o.y1)};
    }
    constexpr Px intersect(const Px& o) const {
        return Px{std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1),
                  std::min(y1, o.y1)};
    }
    constexpr Px grow(float v) const {
        return Px{x0 - v, y0 - v, x1 + v, y1 + v};
    }
    constexpr bool empty() const { return x1 <= x0 || y1 <= y0; }
    constexpr bool intersects(const Px& o) const { return !intersect(o).empty(); }
    constexpr float area() const {
        return empty() ? 0.0f : (x1 - x0) * (y1 - y0);
    }
    /// Grown outwards to multiples of `step`.
    constexpr Px align(float step) const {
        return Px{std::floor(x0 / step) * step, std::floor(y0 / step) * step,
                  std::ceil(x1 / step) * step, std::ceil(y1 / step) * step};
    }
};

/// A rectangle of the scene captured for glass to read, and the first level
/// of the blur chain its glass reads. A capture that starts at level 1 skips
/// the full size copy: its first level is filtered from the scene directly.
struct Capture {
    Px rect;
    std::uint32_t first = 0;
};

/// Adds `c` to a list of captures, merged with the ones it touches. Glass far
/// apart gets separate captures, so two small controls in opposite corners do
/// not copy the whole window between them.
void add_capture(std::vector<Capture>& list, Capture c);

/// The first level of the blur chain a glass element reads: 1 for glass
/// blurred by enough that the shader never reads the sharp backdrop, and 0
/// for clear glass. `probe` is the rectangle its backdrop is measured in, if
/// it is measured.
std::uint32_t first_level(const GlassInst& g, const std::optional<std::array<float, 4>>& probe);

/// The mip level a glass element reads its blur from, and how far around its
/// body it reads the backdrop.
std::pair<std::uint32_t, float> glass_reach(const GlassInst& g, const Px& b, bool probe, float ppp);

/// The inside of a glass element that can be drawn at half resolution, in
/// whole pixels: the part of its body where nothing changes faster than the
/// blur. The lens, rim, edge band and dark line all live in the margin left
/// around it.
std::optional<Px> interior(const DrawData& data, const GlassInst& g, float ppp);

/// The body of a glass element: the union of its shapes.
Px glass_body(const DrawData& data, const GlassInst& g);

/// Where a shape can draw, before its clip.
Px shape_extent(const ShapeInst& s);

/// FNV-1a over 32 bit words.
std::uint64_t hash_bytes(std::uint64_t h, const void* bytes, std::size_t len);

template <typename T>
std::uint64_t hash_struct(std::uint64_t h, const T& value) {
    return hash_bytes(h, &value, sizeof(T));
}

inline constexpr float DAMAGE_TILE = 32.0f;

/// A glass element in a pass.
struct GlassUse {
    std::uint32_t index = 0;
    /// Index into the probe list of the frame, or `u32::MAX`.
    std::uint32_t probe = 0xFFFFFFFFu;
    /// What it draws over, its shadow included.
    Px drawn;
    /// What it reads from the backdrop.
    Px reads;
    std::uint32_t lod = 0;
    /// The first level of the blur chain it reads, see `first_level`.
    std::uint32_t first = 0;
};

/// One item of a pass: a run of shapes with one image, or a glass element.
struct Item {
    struct Shapes {
        std::uint32_t start;
        std::uint32_t end;
        ImageId image;
    };
    struct Glass {
        std::uint32_t index;
    };
    std::variant<Shapes, Glass> data;

    bool is_glass() const { return std::holds_alternative<Glass>(data); }
    std::uint32_t glass_index() const { return std::get<Glass>(data).index; }
    const Shapes& shapes() const { return std::get<Shapes>(data); }
};

struct Pass {
    std::vector<Item> items;
    /// The glass items of the pass, in the same order.
    std::vector<GlassUse> glass;
};

struct Plan {
    std::vector<Pass> passes;
    /// Shapes reordered by pass.
    std::vector<ShapeInst> shapes;
    /// The shapes of each pass while planning.
    std::vector<std::vector<ShapeInst>> pass_shapes;
    /// Emptied passes of earlier frames, kept so planning allocates nothing.
    std::vector<Pass> spare;
};

inline constexpr float TILE = 8.0f;

/// Highest pass that has drawn into each tile (plus one), and the pass whose
/// shadow covers it.
struct Grid {
    std::size_t w = 0;
    std::size_t h = 0;
    std::vector<std::array<std::uint8_t, 2>> cells;

    void reset(const Px& screen);
    void mark(const Px& r, std::uint8_t v);
    void shade(const Px& r, std::uint8_t v);
    std::pair<std::uint8_t, std::uint8_t> query(const Px& r) const;
};

/// Split the command list into passes, see gpu_planner.hpp.
///
/// Every command gets the earliest pass that still draws it after everything
/// it overlaps. Glass additionally needs a pass after the content it covers,
/// so that content is part of its capture. Overlap is tracked on a coarse
/// tile grid, which keeps planning linear in the painted area.
void plan_into(const DrawData& data, const Px& screen, Grid& grid, Plan& plan);

/// Plans into a fresh `Plan`.
Plan plan_passes(const DrawData& data, const Px& screen, Grid& grid);

/// Finds the part of the window that changed since the last frame, and the
/// glass that has to read its backdrop again.
///
/// Every tile of the window keeps a hash of what is drawn on it, in the order
/// of the passes. A glass element sees only the passes before its own, so
/// its input is the hash of the tiles it reads at that point. Glass whose
/// input and look are the same as in the last frame keeps the backdrop it
/// captured then, even when it is drawn again because something next to it
/// changed.
struct Damage {
    std::size_t w = 0;
    std::size_t h = 0;
    std::vector<std::uint64_t> tiles;
    std::vector<std::uint64_t> prev;
    std::vector<std::uint64_t> masks;
    std::uint64_t globals = 0;
    /// The scene texture holds the whole last frame, and the backdrops of
    /// the passes hold what their glass read.
    bool valid = false;
    /// Per glass in plan order: its look, its input and its pass.
    std::vector<std::tuple<std::uint64_t, std::uint64_t, std::uint32_t>> inputs;
    std::vector<std::tuple<std::uint64_t, std::uint64_t, std::uint32_t>> prev_inputs;
    /// For each glass in plan order: it reads its backdrop again.
    std::vector<bool> dirty;
    std::vector<std::uint64_t> looks;
    std::vector<Px> moved;

    /// Returns what to draw again, aligned to whole capture blocks, or
    /// nothing when the frame did not change. The first frame, and any after
    /// `valid` was cleared, is drawn in full.
    std::optional<Px> find(const DrawData& data, const Plan& plan, const Px& screen);
};

/// Box filtered half size image.
std::tuple<std::uint32_t, std::uint32_t, std::vector<std::uint8_t>> halve(
    const std::uint8_t* src, std::uint32_t w, std::uint32_t h);

}  // namespace gpu
}  // namespace fluido
