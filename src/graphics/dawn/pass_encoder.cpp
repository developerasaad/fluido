// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "pass_encoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../path_geometry.hpp"
#include "../raster.hpp"

#include <fluido/text/text_system.hpp>

namespace fluido::graphics::dawn_backend {

namespace {

// Whether one resolved plan draw routes through the material pass.
bool is_material_draw(const PlanDraw& draw) noexcept {
    const Material& material = draw.draw.material;
    return draw.draw.form == DisplayList::Draw::Form::Shape &&
           (material.is_frost() || material.is_glass() ||
            (material.is_solid() &&
             material.solid().shadow.max_alpha > 0.0F));
}

// Blur-chain level count of one frost/glass draw: each level tent-upsamples
// the coarse accumulation, spreading about one coarse texel, so the level
// count follows the full 3-sigma support of the target diffusion radius
// (DESIGN.txt 7.3's planning model; the fixture measures the actual reach
// of the implemented chain).
int blur_levels(float sigma_px) noexcept {
    if (sigma_px < 1.0F) {
        return 0;
    }
    const float support = 3.0F * sigma_px;
    const float levels = std::ceil(std::log2(std::max(support, 2.0F)));
    return int(std::clamp(levels, 1.0F, 6.0F));
}

// Pixel-aligned intersection of a float rect with the target extent.
Rect pixel_rect(const Rect& rect, const PixelSize& extent) noexcept {
    if (rect.is_empty()) {
        return Rect{};
    }
    const float fw = float(extent.width);
    const float fh = float(extent.height);
    const float x0 = std::max(0.0F, std::floor(rect.left()));
    const float y0 = std::max(0.0F, std::floor(rect.top()));
    const float x1 = std::min(fw, std::ceil(rect.right()));
    const float y1 = std::min(fh, std::ceil(rect.bottom()));
    if (x1 <= x0 || y1 <= y0 || x1 > fw || y1 > fh) {
        return Rect{};
    }
    return Rect{Point{x0, y0}, Size{x1 - x0, y1 - y0}};
}

PixelSize rect_pixels(const Rect& rect) noexcept {
    return PixelSize{std::uint32_t(rect.size.width),
                     std::uint32_t(rect.size.height)};
}

} // namespace

namespace {

std::uint64_t hash_mask_key(const MaskKey& key) {
    std::uint64_t hash = 1469598103934665603ull;
    const auto mix = [&hash](const void* data, std::size_t bytes) {
        const auto* octets = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < bytes; ++i) {
            hash ^= octets[i];
            hash *= 1099511628211ull;
        }
    };
    mix(&key.is_stroke, sizeof(key.is_stroke));
    mix(&key.rule, sizeof(key.rule));
    mix(&key.stroke, sizeof(key.stroke));
    for (const Polygon& polygon : key.polygons) {
        mix(polygon.data(), polygon.size() * sizeof(Point));
    }
    return hash;
}

Rect polygon_bounds(const std::vector<Polygon>& polygons) {
    bool any = false;
    float x0 = 0.0F;
    float y0 = 0.0F;
    float x1 = 0.0F;
    float y1 = 0.0F;
    for (const Polygon& polygon : polygons) {
        for (const Point& point : polygon) {
            if (!any) {
                any = true;
                x0 = x1 = point.x;
                y0 = y1 = point.y;
            } else {
                x0 = std::min(x0, point.x);
                y0 = std::min(y0, point.y);
                x1 = std::max(x1, point.x);
                y1 = std::max(y1, point.y);
            }
        }
    }
    if (!any) {
        return Rect{};
    }
    return Rect{Point{x0, y0}, Size{x1 - x0, y1 - y0}};
}

constexpr std::uint32_t kUploadRowAlignment = 256;

} // namespace

MaskEntry* MaskCache::find(const MaskKey& key) {
    const auto it = entries_.find(hash_mask_key(key));
    if (it == entries_.end() || !(it->second.first == key)) {
        return nullptr;
    }
    return &it->second.second;
}

MaskEntry& MaskCache::insert(const MaskKey& key, MaskEntry&& entry) {
    // Bounded: the oldest inserted entry is dropped first.
    if (entries_.size() >= kMaxEntries && !entries_.empty()) {
        entries_.erase(entries_.begin());
    }
    const auto [it, inserted] =
        entries_.emplace(hash_mask_key(key),
                         std::make_pair(key, std::move(entry)));
    (void)inserted;
    return it->second.second;
}

PassEncoder::PassEncoder(const Inputs& inputs) : inputs_(inputs) {}

GpuDrawParams& PassEncoder::append_param() {
    params_.emplace_back();
    return params_.back();
}

void PassEncoder::set_quad(GpuDrawParams& p, float x0, float y0, float x1,
                           float y1) {
    // Triangle-strip order: (x0,y0), (x1,y0), (x0,y1), (x1,y1).
    p.quad[0] = x0;
    p.quad[1] = y0;
    p.quad[2] = x1;
    p.quad[3] = y0;
    p.quad[4] = x0;
    p.quad[5] = y1;
    p.quad[6] = x1;
    p.quad[7] = y1;
}

void PassEncoder::set_quad_corners(GpuDrawParams& p, const Point& top_left,
                                   const Point& top_right,
                                   const Point& bottom_left,
                                   const Point& bottom_right) {
    // Triangle-strip order matching the shader's uv corners: (0,0), (1,0),
    // (0,1), (1,1).
    p.quad[0] = top_left.x;
    p.quad[1] = top_left.y;
    p.quad[2] = top_right.x;
    p.quad[3] = top_right.y;
    p.quad[4] = bottom_left.x;
    p.quad[5] = bottom_left.y;
    p.quad[6] = bottom_right.x;
    p.quad[7] = bottom_right.y;
}

void PassEncoder::set_extent(GpuDrawParams& p) {
    p.inv_t[2] = float(inputs_.extent.width);
    p.inv_t[3] = float(inputs_.extent.height);
}

void PassEncoder::begin_pass(WGPUCommandEncoder encoder, WGPUTextureView view,
                             bool clear, const char* label) {
    WGPURenderPassColorAttachment attachment{};
    attachment.view = view;
    attachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
    attachment.loadOp = clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
    attachment.storeOp = WGPUStoreOp_Store;
    attachment.clearValue = {0.0F, 0.0F, 0.0F, 0.0F};
    WGPURenderPassDescriptor pass{};
    pass.label = sv(label);
    pass.colorAttachmentCount = 1;
    pass.colorAttachments = &attachment;
    scene_pass_ = wgpuCommandEncoderBeginRenderPass(encoder, &pass);
    ++render_passes_;
    wgpuRenderPassEncoderSetBindGroup(scene_pass_, 0, inputs_.params_group, 0,
                                       nullptr);
}

void PassEncoder::begin_scene_pass(WGPUCommandEncoder encoder, bool clear) {
    begin_pass(encoder, inputs_.scene_view, clear, "scene");
}

void PassEncoder::end_open_pass() {
    if (scene_pass_ != nullptr) {
        wgpuRenderPassEncoderEnd(scene_pass_);
        wgpuRenderPassEncoderRelease(scene_pass_);
        scene_pass_ = nullptr;
    }
}

Rect PassEncoder::scissor_rect(const Rect& bounds) const {
    const Rect effective = bounds.intersection(inputs_.damage_bounds);
    if (effective.is_empty()) {
        return Rect{};
    }
    const float fw = float(inputs_.extent.width);
    const float fh = float(inputs_.extent.height);
    const float x0 = std::max(0.0F, std::floor(effective.left()));
    const float y0 = std::max(0.0F, std::floor(effective.top()));
    const float x1 = std::min(fw, std::ceil(effective.right()));
    const float y1 = std::min(fh, std::ceil(effective.bottom()));
    if (x1 <= x0 || y1 <= y0) {
        return Rect{};
    }
    return Rect{Point{x0, y0}, Size{x1 - x0, y1 - y0}};
}

void PassEncoder::set_scissor(WGPURenderPassEncoder pass,
                              const Rect& scissor) {
    wgpuRenderPassEncoderSetScissorRect(
        pass, std::uint32_t(scissor.left()), std::uint32_t(scissor.top()),
        std::uint32_t(scissor.size.width),
        std::uint32_t(scissor.size.height));
}

void PassEncoder::draw_quads(const Rect& scissor, WGPURenderPipeline pipeline,
                             WGPUBindGroup source_group, std::uint32_t first,
                             std::uint32_t count) {
    wgpuRenderPassEncoderSetPipeline(scene_pass_, pipeline);
    wgpuRenderPassEncoderSetBindGroup(scene_pass_, 0, inputs_.params_group, 0,
                                       nullptr);
    wgpuRenderPassEncoderSetBindGroup(scene_pass_, 1, source_group, 0,
                                      nullptr);
    set_scissor(scene_pass_, scissor);
    wgpuRenderPassEncoderDraw(scene_pass_, 4, count, 0, first);
    ++draw_calls_;
}

void PassEncoder::draw_quad(const Rect& scissor, WGPURenderPipeline pipeline,
                            WGPUBindGroup source_group) {
    wgpuRenderPassEncoderSetPipeline(scene_pass_, pipeline);
    wgpuRenderPassEncoderSetBindGroup(scene_pass_, 0, inputs_.params_group, 0,
                                       nullptr);
    if (source_group != nullptr) {
        wgpuRenderPassEncoderSetBindGroup(scene_pass_, 1, source_group, 0,
                                          nullptr);
    }
    set_scissor(scene_pass_, scissor);
    wgpuRenderPassEncoderDraw(scene_pass_, 4, 1, 0,
                              std::uint32_t(params_.size() - 1));
    ++draw_calls_;
}

Result<void> PassEncoder::encode_draw(const PlanDraw& draw) {
    if (draw.draw.form == DisplayList::Draw::Form::Text) {
        return encode_text(draw);
    }
    const Rect scissor = scissor_rect(draw.bounds);
    if (scissor.is_empty()) {
        return {};
    }
    const Transform& t = draw.transform;
    const float determinant = t.m11() * t.m22() - t.m12() * t.m21();
    const bool invertible =
        std::isfinite(determinant) && std::fabs(determinant) > 1e-12F;
    if (!invertible) {
        // A singular or non-finite transform covers no pixels.
        return {};
    }
    const float inv_det = 1.0F / determinant;
    const float inv[4] = {t.m22() * inv_det, -t.m21() * inv_det,
                          -t.m12() * inv_det, t.m11() * inv_det};
    const float pixel_scale =
        std::max(std::sqrt(t.m11() * t.m11() + t.m21() * t.m21()),
                 std::sqrt(t.m12() * t.m12() + t.m22() * t.m22()));

    GpuDrawParams& p = append_param();
    const float opacity = draw.opacity;
    if (draw.draw.form == DisplayList::Draw::Form::Shape) {
        const Color color = draw.draw.material.solid().color;
        p.color[0] = color.red() * opacity;
        p.color[1] = color.green() * opacity;
        p.color[2] = color.blue() * opacity;
        p.color[3] = color.alpha() * opacity;
    } else if (draw.draw.form == DisplayList::Draw::Form::Image) {
        // The image modulate is opaque white scaled by the accumulated
        // opacity; the texels carry their own premultiplied color.
        p.color[0] = opacity;
        p.color[1] = opacity;
        p.color[2] = opacity;
        p.color[3] = opacity;
    } else {
        const Color color = draw.draw.color;
        p.color[0] = color.red() * opacity;
        p.color[1] = color.green() * opacity;
        p.color[2] = color.blue() * opacity;
        p.color[3] = color.alpha() * opacity;
    }
    p.inv[0] = inv[0];
    p.inv[1] = inv[1];
    p.inv[2] = inv[2];
    p.inv[3] = inv[3];
    p.inv_t[0] = -(inv[0] * t.dx() + inv[2] * t.dy());
    p.inv_t[1] = -(inv[1] * t.dx() + inv[3] * t.dy());
    set_extent(p);

    const DisplayList::Draw::Form form = draw.draw.form;
    if (form == DisplayList::Draw::Form::Shape) {
        const Rect& local = draw.draw.shape.bounds;
        p.bounds[0] = local.left();
        p.bounds[1] = local.top();
        p.bounds[2] = local.right();
        p.bounds[3] = local.bottom();
        p.shape[0] = draw.draw.shape.kind == ShapeKind::Rectangle ? 0.0F
                       : draw.draw.shape.kind == ShapeKind::RoundedRectangle
                           ? 1.0F
                           : 2.0F;
        p.shape[1] = draw.draw.shape.corner_radius;
        p.shape[2] = pixel_scale;
        p.shape[3] = 0.0F;
        // Conservative raster quad: transformed bounds plus a pixel of
        // padding for the coverage band.
        const Point corners[4] = {
            t.map(Point{local.left(), local.top()}),
            t.map(Point{local.right(), local.top()}),
            t.map(Point{local.right(), local.bottom()}),
            t.map(Point{local.left(), local.bottom()}),
        };
        float x0 = corners[0].x;
        float y0 = corners[0].y;
        float x1 = corners[0].x;
        float y1 = corners[0].y;
        for (const Point& c : corners) {
            x0 = std::min(x0, c.x);
            y0 = std::min(y0, c.y);
            x1 = std::max(x1, c.x);
            y1 = std::max(y1, c.y);
        }
        const float pad = 1.5F;
        set_quad(p, x0 - pad, y0 - pad, x1 + pad, y1 + pad);
        draw_quad(scissor, inputs_.pipelines->shape(), nullptr);
        return {};
    }

    if (form == DisplayList::Draw::Form::PathFill ||
        form == DisplayList::Draw::Form::PathStroke) {
        const Result<const MaskEntry*> mask = ensure_mask(draw);
        if (!mask.has_value()) {
            params_.pop_back();
            return std::unexpected(mask.error());
        }
        const MaskEntry* entry = mask.value();
        set_quad(p, entry->origin_x, entry->origin_y,
                 entry->origin_x + entry->extent_x,
                 entry->origin_y + entry->extent_y);
        draw_quad(scissor, inputs_.pipelines->mask(), entry->group.get());
        return {};
    }

    // Image draw: the quad is the transformed destination rectangle's
    // corners in strip order, so rotated draws sample correctly.
    const ImageRegistry::Stored* image = inputs_.images->find(draw.draw.image);
    if (image == nullptr || image->retired) {
        params_.pop_back();
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            inputs_.images->missing_image_message(draw.draw.image)));
    }
    const Rect& dest = draw.draw.destination;
    set_quad_corners(p, t.map(Point{dest.left(), dest.top()}),
                      t.map(Point{dest.right(), dest.top()}),
                      t.map(Point{dest.left(), dest.bottom()}),
                      t.map(Point{dest.right(), dest.bottom()}));
    draw_quad(scissor, inputs_.pipelines->image(), image->group.get());
    return {};
}

Result<void> PassEncoder::encode_text(const PlanDraw& draw) {
    if (inputs_.text == nullptr || inputs_.glyph_atlas == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "text draw encoded without the glyph source lease"));
    }
    TextSystem& text = *inputs_.text;
    const TextLayout& layout = draw.draw.layout;
    const Point& origin = draw.draw.position;
    const Color& color = draw.draw.color;
    const Transform& t = draw.transform;
    const float opacity = draw.opacity;
    const Rect scissor = scissor_rect(draw.bounds);
    if (scissor.is_empty()) {
        return {};
    }
    const float pixel_scale =
        std::max(std::sqrt(t.m11() * t.m11() + t.m21() * t.m21()),
                 std::sqrt(t.m12() * t.m12() + t.m22() * t.m22()));
    if (!std::isfinite(pixel_scale) || pixel_scale <= 0.0F) {
        return {}; // singular: covers no pixels (mirrors other draws)
    }
    const float lu_per_px = 1.0F / pixel_scale;

    // Glyph runs batch per atlas page: one instanced draw call per
    // contiguous page segment, preserving the layout's glyph order.
    std::uint32_t run_first = 0;
    std::uint32_t run_count = 0;
    WGPUBindGroup run_group = nullptr;
    const auto flush_run = [&]() {
        if (run_count > 0 && run_group != nullptr) {
            draw_quads(scissor, inputs_.pipelines->glyph(), run_group,
                       run_first, run_count);
        }
        run_count = 0;
    };

    for (const GlyphPlacement& placement : layout.glyphs()) {
        const std::uint32_t raster_height = std::clamp(
            static_cast<std::uint32_t>(
                std::lround(placement.font_size * pixel_scale)),
            1U, 4096U);
        const GlyphKey key{placement.font, placement.glyph, raster_height};
        const GlyphAtlas::Entry* entry = inputs_.glyph_atlas->ensure(
            key, text, inputs_.device, inputs_.queue, *inputs_.pipelines);
        if (entry == nullptr) {
            flush_run();
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "text draw: glyph rasterization failed for the frame's "
                "font lease"));
        }
        if (entry->extent.is_empty()) {
            continue; // blank glyph (e.g. a space): nothing to draw
        }
        WGPUBindGroup page_group = inputs_.glyph_atlas->page_group(
            entry->page, inputs_.device, *inputs_.pipelines);
        if (page_group == nullptr) {
            flush_run();
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "text draw: glyph atlas bind group creation failed"));
        }
        const float x0 = origin.x + placement.position.x +
                         entry->bearing_x_px * lu_per_px;
        const float y0 = origin.y + placement.position.y -
                         entry->bearing_y_px * lu_per_px;
        const float width = float(entry->extent.width) * lu_per_px;
        const float height = float(entry->extent.height) * lu_per_px;

        if (page_group != run_group) {
            flush_run();
            run_group = page_group;
            run_first = static_cast<std::uint32_t>(params_.size());
        }

        GpuDrawParams& p = append_param();
        set_quad_corners(
            p,
            t.map(Point{x0, y0}),
            t.map(Point{x0 + width, y0}),
            t.map(Point{x0, y0 + height}),
            t.map(Point{x0 + width, y0 + height}));
        const float alpha = color.alpha() * opacity;
        p.color[0] = color.red() * opacity;
        p.color[1] = color.green() * opacity;
        p.color[2] = color.blue() * opacity;
        p.color[3] = alpha;
        const float page = float(GlyphAtlas::kPageSize);
        p.uv[0] = float(entry->x) / page;
        p.uv[1] = float(entry->y) / page;
        p.uv[2] = float(entry->x + entry->extent.width) / page;
        p.uv[3] = float(entry->y + entry->extent.height) / page;
        set_extent(p);
        ++run_count;
    }
    flush_run();
    return {};
}

Result<const MaskEntry*> PassEncoder::ensure_mask(const PlanDraw& draw) {
    const Transform& t = draw.transform;
    const float pixel_scale =
        std::max(std::sqrt(t.m11() * t.m11() + t.m21() * t.m21()),
                 std::sqrt(t.m12() * t.m12() + t.m22() * t.m22()));
    // Flatten in local units with a chordal tolerance derived from the
    // target resolution.
    const float tolerance =
        std::max(0.05F, 0.25F / std::max(pixel_scale, 1e-6F));

    MaskKey key;
    key.is_stroke = draw.draw.form == DisplayList::Draw::Form::PathStroke;
    key.rule = draw.draw.path.fill_rule();
    key.stroke = draw.draw.stroke;
    if (key.is_stroke) {
        const std::vector<Polygon> outline =
            stroke_outline(draw.draw.path, draw.draw.stroke, tolerance);
        for (const Polygon& polygon : outline) {
            Polygon mapped;
            mapped.reserve(polygon.size());
            for (const Point& point : polygon) {
                mapped.push_back(t.map(point));
            }
            key.polygons.push_back(std::move(mapped));
        }
    } else {
        const std::vector<Polygon> polygons =
            flatten_path(draw.draw.path, tolerance);
        for (const Polygon& polygon : polygons) {
            Polygon mapped;
            mapped.reserve(polygon.size());
            for (const Point& point : polygon) {
                mapped.push_back(t.map(point));
            }
            key.polygons.push_back(std::move(mapped));
        }
    }

    if (MaskEntry* cached = inputs_.masks->find(key)) {
        return cached;
    }
    Result<MaskEntry> rastered = rasterize_mask(key);
    if (!rastered.has_value()) {
        return std::unexpected(rastered.error());
    }
    MaskEntry& stored = inputs_.masks->insert(key, std::move(rastered.value()));
    return &stored;
}

Result<MaskEntry> PassEncoder::rasterize_mask(const MaskKey& key) {
    MaskEntry entry;
    const Rect bounds = polygon_bounds(key.polygons);
    if (bounds.is_empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "path mask rasterization: empty polygon bounds"));
    }
    const float pad = 1.0F;
    const float x0f = std::max(0.0F, std::floor(bounds.left() - pad));
    const float y0f = std::max(0.0F, std::floor(bounds.top() - pad));
    const float x1f = std::min(float(inputs_.extent.width),
                               std::ceil(bounds.right() + pad));
    const float y1f = std::min(float(inputs_.extent.height),
                               std::ceil(bounds.bottom() + pad));
    const std::uint32_t width = std::uint32_t(x1f - x0f);
    const std::uint32_t height = std::uint32_t(y1f - y0f);
    if (width == 0 || height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "path mask rasterization: degenerate mask extent"));
    }

    // Mask-local polygons.
    std::vector<Polygon> local_polygons;
    local_polygons.reserve(key.polygons.size());
    for (const Polygon& polygon : key.polygons) {
        Polygon local;
        local.reserve(polygon.size());
        for (const Point& point : polygon) {
            local.push_back(Point{point.x - x0f, point.y - y0f});
        }
        local_polygons.push_back(std::move(local));
    }
    // Strokes always fill their outline with the winding rule (union);
    // path fills use the path's own rule.
    const FillRule rule = key.is_stroke ? FillRule::Winding : key.rule;
    const RasterMask mask =
        rasterize_region(width, height, local_polygons, rule);

    // Staged upload rows padded to the texture-copy alignment.
    const std::uint32_t pitch =
        ((width + kUploadRowAlignment - 1) / kUploadRowAlignment) *
        kUploadRowAlignment;
    std::vector<std::uint8_t> staged(std::size_t(pitch) * height, 0);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::memcpy(staged.data() + std::size_t(y) * pitch,
                    mask.coverage.data() + std::size_t(y) * width, width);
    }

    WGPUTextureDescriptor texture_desc{};
    texture_desc.label = sv("path-mask");
    texture_desc.usage = WGPUTextureUsage_TextureBinding |
                          WGPUTextureUsage_CopyDst;
    texture_desc.dimension = WGPUTextureDimension_2D;
    texture_desc.size = {width, height, 1};
    texture_desc.format = WGPUTextureFormat_R8Unorm;
    texture_desc.mipLevelCount = 1;
    texture_desc.sampleCount = 1;
    entry.texture = TextureHandle(
        wgpuDeviceCreateTexture(inputs_.device, &texture_desc));
    if (!entry.texture) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "mask texture creation failed"));
    }
    entry.view = TextureViewHandle(
        wgpuTextureCreateView(entry.texture.get(), nullptr));
    if (!entry.view) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "mask texture view creation failed"));
    }
    entry.group = inputs_.pipelines->make_source_group(
        inputs_.device, entry.view.get(), inputs_.pipelines->nearest_sampler());
    if (!entry.group) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "mask bind group creation failed"));
    }

    WGPUTexelCopyTextureInfo destination{};
    destination.texture = entry.texture.get();
    destination.mipLevel = 0;
    destination.origin = {0, 0, 0};
    destination.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout{};
    layout.offset = 0;
    layout.bytesPerRow = pitch;
    layout.rowsPerImage = height;
    const WGPUExtent3D copy_size{width, height, 1};
    wgpuQueueWriteTexture(inputs_.queue, &destination, staged.data(),
                          staged.size(), &layout, &copy_size);
    ++uploads_;

    entry.origin_x = x0f;
    entry.origin_y = y0f;
    entry.extent_x = float(width);
    entry.extent_y = float(height);
    return entry;
}

TexturePool::Entry PassEncoder::acquire_scratch(const PixelSize& extent,
                                                 const char* label) {
    return inputs_.pool->acquire(inputs_.device, extent,
                                 WGPUTextureFormat_RGBA16Float,
                                 WGPUTextureUsage_RenderAttachment |
                                     WGPUTextureUsage_TextureBinding,
                                 label);
}

void PassEncoder::full_quad(GpuDrawParams& p, const PixelSize& extent) {
    // The quad spans this pass's own attachment in pass pixels, so the
    // vertex extent must be the pass extent (vs_main's inv_t.zw), never
    // the frame extent: a frame-extent mapping compresses the quad into
    // the top-left fraction of the attachment.
    set_quad(p, 0.0F, 0.0F, float(extent.width), float(extent.height));
    p.inv_t[2] = float(extent.width);
    p.inv_t[3] = float(extent.height);
}

Result<void> PassEncoder::encode_material_pass(
    WGPUCommandEncoder encoder, const std::vector<MaterialDraw>& draws,
    float merge_distance_px) {
    if (draws.empty()) {
        return {};
    }

    // Union capture region of the draws. The coverage bounds already
    // include each material's effect reach; partial damage narrows the
    // capture to what the damaged pixels can sample from.
    Rect region;
    bool any_blur = false;
    float sigma_px = 0.0F;
    const Material& representative = draws.front().draw->draw.material;
    for (const MaterialDraw& material_draw : draws) {
        const PlanDraw& draw = *material_draw.draw;
        region = region.unite(draw.coverage_bounds);
        const Material& material = draw.draw.material;
        if (material.is_frost()) {
            any_blur = true;
            sigma_px = std::max(sigma_px,
                                material.frost().blur_sigma * inputs_.scale);
        } else if (material.is_glass()) {
            any_blur = true;
            sigma_px = std::max(
                sigma_px, material.glass().frost.blur_sigma * inputs_.scale);
        }
    }
    Rect roi = pixel_rect(region, inputs_.extent);
    if (roi.is_empty()) {
        return {};
    }
    if (!inputs_.full_damage) {
        const float reach = representative.effect_reach() * inputs_.scale;
        const Rect& damage = inputs_.damage_bounds;
        const Rect sample_zone =
            Rect{Point{damage.left() - reach, damage.top() - reach},
                 Size{damage.size.width + 2.0F * reach,
                      damage.size.height + 2.0F * reach}};
        roi = pixel_rect(roi.intersection(sample_zone), inputs_.extent);
        if (roi.is_empty()) {
            return {};
        }
    }
    const Rect scissor = scissor_rect(roi);
    if (scissor.is_empty()) {
        // Nothing in the material's own region is damaged: the scene
        // content beneath is unchanged and the material stays as-is.
        return {};
    }
    const PixelSize roi_size = rect_pixels(roi);

    end_open_pass();

    // Shape records: each member's local mapping of the target space.
    const std::size_t shape_start = mat_shapes_.size();
    for (const MaterialDraw& material_draw : draws) {
        const PlanDraw& draw = *material_draw.draw;
        const Transform& t = draw.transform;
        const float determinant = t.m11() * t.m22() - t.m12() * t.m21();
        if (!std::isfinite(determinant) ||
            std::fabs(determinant) < 1e-12F) {
            return std::unexpected(Error(
                ErrorCode::InvalidArgument,
                "material pass: singular shape transform"));
        }
        const float inv_det = 1.0F / determinant;
        GpuMatShape shape{};
        const Rect& local = draw.draw.shape.bounds;
        shape.bounds[0] = local.left();
        shape.bounds[1] = local.top();
        shape.bounds[2] = local.right();
        shape.bounds[3] = local.bottom();
        shape.shape[0] = draw.draw.shape.kind == ShapeKind::Rectangle
                             ? 0.0F
                         : draw.draw.shape.kind == ShapeKind::RoundedRectangle
                             ? 1.0F
                             : 2.0F;
        shape.shape[1] = draw.draw.shape.corner_radius;
        shape.shape[2] = std::max(
            std::sqrt(t.m11() * t.m11() + t.m21() * t.m21()),
            std::sqrt(t.m12() * t.m12() + t.m22() * t.m22()));
        shape.shape[3] = 0.0F;
        shape.inv[0] = t.m22() * inv_det;
        shape.inv[1] = -t.m21() * inv_det;
        shape.inv[2] = -t.m12() * inv_det;
        shape.inv[3] = t.m11() * inv_det;
        shape.inv_t[0] = -(shape.inv[0] * t.dx() + shape.inv[2] * t.dy());
        shape.inv_t[1] = -(shape.inv[1] * t.dx() + shape.inv[3] * t.dy());
        shape.inv_t[2] = float(inputs_.extent.width);
        shape.inv_t[3] = float(inputs_.extent.height);
        mat_shapes_.push_back(shape);
    }

    // Parameter records: one per member; grouped members share the shape
    // run [shape_start, shape_start + count) and the merge distance.
    // glass() assembles a value copy (frost plus the optics fields), so
    // the copy lives in the loop's outer scope: the shadow pointer taken
    // from it must outlive the branch that made the copy.
    GlassMaterial glass_value{};
    const float merge_px = draws.size() > 1 ? merge_distance_px : 0.0F;
    for (const MaterialDraw& material_draw : draws) {
        const PlanDraw& draw = *material_draw.draw;
        const Material& material = draw.draw.material;
        GpuMatParams mp{};
        // The tint/solid color is linear premultiplied; the shader treats
        // the record's channels as the straight tint color.
        const Color tint = material.is_solid() ? material.solid().color
                                                : material.frost().tint_color;
        const float unassociate =
            tint.alpha() > 0.0F ? 1.0F / tint.alpha() : 0.0F;
        mp.color[0] = tint.red() * unassociate;
        mp.color[1] = tint.green() * unassociate;
        mp.color[2] = tint.blue() * unassociate;
        mp.color[3] = 1.0F;

        const ShadowSpec* shadow = nullptr;
        if (material.is_solid()) {
            mp.group[3] = 0.0F; // solid kind
            mp.mat[2] = material.solid().color.alpha();
            shadow = &material.solid().shadow;
        } else if (material.is_frost()) {
            const FrostMaterial& frost = material.frost();
            mp.mat[0] = frost.blur_sigma * inputs_.scale;
            mp.mat[1] = frost.tint_weight;
            mp.mat[2] = frost.opacity;
            mp.group[3] = 1.0F; // frost kind
            shadow = &frost.shadow;
        } else {
            glass_value = material.glass();
            const GlassMaterial& glass = glass_value;
            mp.mat[0] = glass.frost.blur_sigma * inputs_.scale;
            mp.mat[1] = glass.frost.tint_weight;
            mp.mat[2] = glass.frost.opacity;
            mp.mat[3] = glass.edge_width * inputs_.scale;
            mp.optics[0] = glass.max_offset * inputs_.scale;
            mp.optics[1] = glass.dispersion * 0.35F * inputs_.scale;
            mp.optics[2] = glass.highlight;
            mp.optics[3] = glass.edge_darkening;
            mp.group[3] = 2.0F; // glass kind
            shadow = &glass.frost.shadow;
        }
        if (shadow != nullptr) {
            mp.shadow[0] = std::max(shadow->sigma * inputs_.scale, 0.1F);
            mp.shadow[1] = shadow->offset_y * inputs_.scale;
            mp.shadow[2] = shadow->max_alpha;
            mp.shadow[3] = 0.0F;
        }
        mp.group[0] = float(shape_start);
        mp.group[1] = float(draws.size());
        mp.group[2] = merge_px * inputs_.scale;
        mp.capture[0] = roi.left();
        mp.capture[1] = roi.top();
        mp.capture[2] = roi.right();
        mp.capture[3] = roi.bottom();
        mat_params_.push_back(mp);
    }

    // Backdrop chain: seed the capture with the scene composited over the
    // render background (identity on transparent targets), then the
    // dual-filter blur levels. Shadow-only solids need no backdrop.
    TexturePool::Entry blurred;
    if (any_blur) {
        TexturePool::Entry capture = acquire_scratch(roi_size, "material-capture");
        if (!capture.texture) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure, "material capture texture failed"));
        }

        // Seed pass over the capture: reads the scene, writes the capture.
        // The record's bounds carry the capture region in target pixels
        // and inv_t.xy the target extent; the seed fragment maps capture
        // texels to the scene region exactly.
        {
            GpuDrawParams& p = append_param();
            full_quad(p, roi_size);
            p.bounds[0] = roi.left();
            p.bounds[1] = roi.top();
            p.bounds[2] = roi.right();
            p.bounds[3] = roi.bottom();
            p.inv_t[0] = float(inputs_.extent.width);
            p.inv_t[1] = float(inputs_.extent.height);
            const Color& seed = inputs_.backdrop_seed;
            p.color[0] = seed.red();
            p.color[1] = seed.green();
            p.color[2] = seed.blue();
            p.color[3] = seed.alpha();
            BindGroupHandle seed_group = inputs_.pipelines->make_blur_group(
                inputs_.device, inputs_.scene_view, inputs_.scene_view,
                inputs_.pipelines->linear_sampler());
            if (!seed_group) {
                return std::unexpected(Error(
                    ErrorCode::GpuFailure,
                    "material seed bind group creation failed"));
            }
            scratch_groups_.push_back(std::move(seed_group));
            begin_pass(encoder, capture.view.get(), true, "material-seed");
            draw_quad(Rect{Point{}, Size{float(roi_size.width),
                                         float(roi_size.height)}},
                      inputs_.pipelines->seed(),
                      scratch_groups_.back().get());
            end_open_pass();
        }
        // Dual-filter chain: downsample levels, then the accumulating
        // upsample levels back to the capture resolution. Every level is
        // kept alive on the scratch list until the submission is queued.
        std::vector<TexturePool::Entry> levels;
        std::vector<BindGroupHandle>& groups = scratch_groups_;
        const int level_count = blur_levels(sigma_px);
        levels.push_back(std::move(capture));
        for (int level = 1; level <= level_count; ++level) {
            const PixelSize previous = levels.back().extent;
            const PixelSize next{std::max(previous.width / 2, 1u),
                                 std::max(previous.height / 2, 1u)};
            TexturePool::Entry entry = acquire_scratch(next, "blur-down");
            if (!entry.texture) {
                return std::unexpected(Error(
                    ErrorCode::GpuFailure, "blur level texture failed"));
            }
            groups.push_back(inputs_.pipelines->make_blur_group(
                inputs_.device, levels.back().view.get(),
                levels.back().view.get(),
                inputs_.pipelines->linear_sampler()));
            GpuDrawParams& p = append_param();
            full_quad(p, next);
            begin_pass(encoder, entry.view.get(), true, "blur-down");
            draw_quad(Rect{Point{}, Size{float(next.width),
                                         float(next.height)}},
                      inputs_.pipelines->downsample(), groups.back().get());
            end_open_pass();
            levels.push_back(std::move(entry));
        }
        // Accumulating upsample chain: the coarsest detail level starts
        // the accumulation, and every finer level tent-upsamples the
        // previous accumulation. accum.front() is the coarsest
        // accumulation; accum.back() ends at the capture resolution.
        std::vector<TexturePool::Entry> accum;
        for (int level = level_count - 1; level >= 0; --level) {
            const WGPUTextureView coarse =
                level == level_count - 1
                    ? levels[std::size_t(level_count)].view.get()
                    : accum.back().view.get();
            TexturePool::Entry entry =
                acquire_scratch(levels[std::size_t(level)].extent, "blur-up");
            if (!entry.texture) {
                return std::unexpected(Error(
                    ErrorCode::GpuFailure, "blur accumulation texture failed"));
            }
            groups.push_back(inputs_.pipelines->make_blur_group(
                inputs_.device, levels[std::size_t(level)].view.get(),
                coarse, inputs_.pipelines->linear_sampler()));
            GpuDrawParams& p = append_param();
            full_quad(p, levels[std::size_t(level)].extent);
            begin_pass(encoder, entry.view.get(), true, "blur-up");
            draw_quad(Rect{Point{}, Size{float(levels[std::size_t(level)].extent.width),
                                         float(levels[std::size_t(level)].extent.height)}},
                      inputs_.pipelines->upsample(), groups.back().get());
            end_open_pass();
            accum.push_back(std::move(entry));
        }
        if (!accum.empty()) {
            blurred = std::move(accum.back());
        } else {
            blurred = std::move(levels.front());
        }
        // The final blurred texture stays directly referenced; every other
        // chain texture moves to the scratch list.
        if (layers_in_use_.empty() ||
            layers_in_use_.back().texture.get() != blurred.texture.get()) {
            layers_in_use_.push_back(std::move(blurred));
        }
        for (TexturePool::Entry& level : levels) {
            scratch_in_use_.push_back(std::move(level));
        }
        for (TexturePool::Entry& entry : accum) {
            scratch_in_use_.push_back(std::move(entry));
        }
    }

    // The material pass onto the scene: one quad per member over the
    // region, scissored to the damaged part, sampling the blurred capture.
    {
        const std::size_t mat_base = mat_params_.size() - draws.size();
        for (std::size_t i = 0; i < draws.size(); ++i) {
            GpuDrawParams& p = append_param();
            set_quad(p, roi.left(), roi.top(), roi.right(), roi.bottom());
            set_extent(p);
            // uv.x carries this draw's material record index; the identity
            // inverse only keeps the record finite.
            p.uv[0] = float(mat_base + i);
            p.inv[0] = 1.0F;
            p.inv[3] = 1.0F;
        }
        WGPUTextureView sampled =
            any_blur
                ? layers_in_use_.back().view.get()
                : inputs_.dummy_view;
        if (sampled == nullptr) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "material pass: no backdrop texture available"));
        }
        BindGroupHandle source = inputs_.pipelines->make_source_group(
            inputs_.device, sampled, inputs_.pipelines->linear_sampler());
        if (!source) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure, "material pass source group failed"));
        }
        begin_pass(encoder, inputs_.scene_view, false, "material");
        wgpuRenderPassEncoderSetBindGroup(scene_pass_, 2,
                                          inputs_.materials_group, 0, nullptr);
        for (std::size_t i = 0; i < draws.size(); ++i) {
            wgpuRenderPassEncoderSetPipeline(scene_pass_,
                                             inputs_.pipelines->material());
            wgpuRenderPassEncoderSetBindGroup(scene_pass_, 0,
                                              inputs_.params_group, 0,
                                              nullptr);
            wgpuRenderPassEncoderSetBindGroup(scene_pass_, 1, source.get(),
                                               0, nullptr);
            set_scissor(scene_pass_, scissor);
            wgpuRenderPassEncoderDraw(scene_pass_, 4, 1, 0,
                                      std::uint32_t(params_.size() -
                                                    draws.size() + i));
            ++draw_calls_;
        }
        end_open_pass();
        layer_groups_.push_back(std::move(source));
    }
    return {};
}

Result<void> PassEncoder::encode(WGPUCommandEncoder encoder,
                                 const RenderTarget& target,
                                 const RenderOptions& options) {
    // Full damage clears the whole scene with the pass load op; partial
    // damage clears the damaged region through the clear pipeline first.
    // The composited embedding mode seeds the same regions from the
    // authorized imported backdrop instead: the scene's base is the
    // granted content, never a fabricated color.
    const bool composited = inputs_.external_backdrop != nullptr;
    if (composited) {
        begin_scene_pass(encoder, false);
        const Rect region = inputs_.full_damage
                                ? Rect{Point{}, Size{float(inputs_.extent.width),
                                                     float(inputs_.extent.height)}}
                                : inputs_.damage_bounds;
        GpuDrawParams& seed = append_param();
        set_quad(seed, region.left(), region.top(), region.right(),
                 region.bottom());
        set_extent(seed);
        draw_quad(region, inputs_.pipelines->backdrop_seed(),
                  inputs_.external_backdrop_group);
    } else if (inputs_.full_damage) {
        begin_scene_pass(encoder, true);
    } else {
        begin_scene_pass(encoder, false);
        GpuDrawParams& clear = append_param();
        const Rect& damage = inputs_.damage_bounds;
        set_quad(clear, damage.left(), damage.top(), damage.right(),
                 damage.bottom());
        clear.color[0] = 0.0F;
        clear.color[1] = 0.0F;
        clear.color[2] = 0.0F;
        clear.color[3] = 0.0F;
        set_extent(clear);
        draw_quad(damage, inputs_.pipelines->clear(), nullptr);
    }

    const std::vector<PlanEntry>& entries = inputs_.plan->entries;
    for (std::size_t entry_index = 0; entry_index < entries.size();
         ++entry_index) {
        const PlanEntry& entry = entries[entry_index];
        switch (entry.kind) {
        case PlanEntry::Kind::Draw: {
            // A material pass ends the scene pass; the next plain draw
            // reopens it (load) and continues over the composited scene.
            if (scene_pass_ == nullptr &&
                !is_material_draw(entry.draw)) {
                begin_scene_pass(encoder, false);
            }
            if (is_material_draw(entry.draw)) {
                // Material route: a grouped draw renders once with its
                // whole group at the first member's position; the other
                // members were covered by that pass.
                if (entry.draw.material_group >= 0) {
                    const MaterialGroupPlan& group =
                        inputs_.plan->material_groups[std::size_t(
                            entry.draw.material_group)];
                    if (group.members.empty() ||
                        group.members.front() != entry_index) {
                        break;
                    }
                    std::vector<MaterialDraw> members;
                    members.reserve(group.members.size());
                    for (const std::size_t member : group.members) {
                        members.push_back(
                            MaterialDraw{&entries[member].draw, 0});
                    }
                    const Result<void> material = encode_material_pass(
                        encoder, members, group.merge_distance);
                    if (!material.has_value()) {
                        return std::unexpected(material.error());
                    }
                    break;
                }
                std::vector<MaterialDraw> single;
                single.push_back(MaterialDraw{&entry.draw, 0});
                const Result<void> material =
                    encode_material_pass(encoder, single, 0.0F);
                if (!material.has_value()) {
                    return std::unexpected(material.error());
                }
                break;
            }
            const Result<void> drawn = encode_draw(entry.draw);
            if (!drawn.has_value()) {
                return std::unexpected(drawn.error());
            }
            break;
        }
        case PlanEntry::Kind::GroupBegin: {
            end_open_pass();
            LayerFrame layer;
            layer.texture = inputs_.pool->acquire(
                inputs_.device, inputs_.extent, WGPUTextureFormat_RGBA16Float,
                WGPUTextureUsage_RenderAttachment |
                    WGPUTextureUsage_TextureBinding,
                "layer");
            if (!layer.texture.texture) {
                return std::unexpected(Error(
                    ErrorCode::GpuFailure,
                    "layer texture acquisition failed"));
            }
            layer.group = inputs_.pipelines->make_source_group(
                inputs_.device, layer.texture.view.get(),
                inputs_.pipelines->linear_sampler());
            begin_pass(encoder, layer.texture.view.get(), true, "layer");
            layers_in_use_.push_back(std::move(layer.texture));
            layer_groups_.push_back(std::move(layer.group));
            break;
        }
        case PlanEntry::Kind::GroupEnd: {
            // Composite the closed layer once at group opacity, clipped to
            // the damaged region.
            end_open_pass();
            begin_scene_pass(encoder, false);
            GpuDrawParams& composite = append_param();
            set_quad(composite, 0.0F, 0.0F, float(inputs_.extent.width),
                     float(inputs_.extent.height));
            composite.color[0] = 1.0F;
            composite.color[1] = 1.0F;
            composite.color[2] = 1.0F;
            composite.color[3] = entry.group_opacity;
            set_extent(composite);
            draw_quad(inputs_.damage_bounds, inputs_.pipelines->layer(),
                      layer_groups_.back().get());
            layer_groups_.pop_back();
            break;
        }
        }
    }
    end_open_pass();

    // The single output conversion pass over the whole target.
    {
        const TargetMetadata& metadata = target.metadata();
        GpuDrawParams& out = append_param();
        set_quad(out, 0.0F, 0.0F, float(inputs_.extent.width),
                 float(inputs_.extent.height));
        out.color[0] = options.background.red();
        out.color[1] = options.background.green();
        out.color[2] = options.background.blue();
        out.color[3] = options.background.alpha();
        float mode = 0.0F;
        if (metadata.format == TargetFormat::Rgba8SrgbEncoded ||
            metadata.format == TargetFormat::Bgra8SrgbEncoded) {
            // Both 8-bit encoded targets use the encoded byte modes; the
            // BGRA target only swaps the channel order at the store.
            mode = metadata.alpha == TargetAlpha::Opaque     ? 2.0F
                   : metadata.alpha == TargetAlpha::Premultiplied ? 1.0F
                                                                  : 0.0F;
        } else {
            mode = metadata.alpha == TargetAlpha::Premultiplied ? 4.0F : 3.0F;
        }
        out.shape[0] = mode;
        out.shape[1] = 0.0F;
        out.shape[2] = 1.0F;
        out.shape[3] = 0.0F;
        out.inv[0] = 1.0F;
        out.inv[3] = 1.0F;
        set_extent(out);
        begin_pass(encoder, inputs_.target_view, true, "output");
        draw_quad(Rect{Point{}, Size{float(inputs_.extent.width),
                                     float(inputs_.extent.height)}},
                  inputs_.pipelines->output(target.metadata().format),
                  inputs_.scene_source_group);
        end_open_pass();
    }
    return {};
}

} // namespace fluido::graphics::dawn_backend
