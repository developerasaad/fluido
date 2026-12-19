// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "pass_encoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../path_geometry.hpp"
#include "../raster.hpp"

namespace fluido::graphics::dawn_backend {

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

Result<void> PassEncoder::encode(WGPUCommandEncoder encoder,
                                 const RenderTarget& target,
                                 const RenderOptions& options) {
    // Full damage clears the whole scene with the pass load op; partial
    // damage clears the damaged region through the clear pipeline first.
    if (inputs_.full_damage) {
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

    for (const PlanEntry& entry : inputs_.plan->entries) {
        switch (entry.kind) {
        case PlanEntry::Kind::Draw: {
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
        if (metadata.format == TargetFormat::Rgba8SrgbEncoded) {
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
