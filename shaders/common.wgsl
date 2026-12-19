// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Shared WGSL of the graphics pass shaders: the draw-parameter record, the
// vertex stage shared by every draw pipeline and the color transfer
// helpers. This file is concatenated ahead of shape.wgsl and composite.wgsl
// at module compile time.

struct DrawParams {
    // Target-space quad corners in triangle-strip order.
    quad: array<vec2f, 4>,
    // Premultiplied linear color modulated by the accumulated opacity.
    color: vec4f,
    // Local-space rectangle of the shape: x0, y0, x1, y1.
    bounds: vec4f,
    // kind (0 rect, 1 rounded, 2 ellipse), corner radius, pixel scale of
    // the local space, spare.
    shape: vec4f,
    // Spare slot (reserved).
    uv: vec4f,
    // Inverse 2x2 of the draw transform, columns packed x,y and z,w.
    inv: vec4f,
    // xy = inverse translation; zw = extent of the pass in pixels.
    inv_t: vec4f,
};

@group(0) @binding(0)
var<storage, read> params: array<DrawParams>;

// Sampled source of the draw pipelines: the rasterized coverage mask of a
// path or stroke, an image texture, a compositing layer texture or the
// persistent scene texture at output. The bind group content differs per
// draw; every pipeline uses these same two slots.
@group(1) @binding(0) var source_texture: texture_2d<f32>;
@group(1) @binding(1) var source_sampler: sampler;

struct VsOut {
    @builtin(position) position: vec4f,
    // The draw's parameter index, constant across the instance's vertices.
    @location(0) instance: f32,
    // Quad-relative source coordinates, (0,0)..(1,1) over the corners; the
    // rasterizer interpolates them affinely so rotated quads sample
    // correctly.
    @location(1) uv: vec2f,
};

@vertex
fn vs_main(@builtin(vertex_index) vi: u32,
           @builtin(instance_index) ii: u32) -> VsOut {
    let p = params[ii];
    let corner = p.quad[vi];
    let extent = p.inv_t.zw;
    var uvs = array<vec2f, 4>(vec2f(0.0, 0.0), vec2f(1.0, 0.0),
                              vec2f(0.0, 1.0), vec2f(1.0, 1.0));
    var out: VsOut;
    // Top-left pixel coordinates to clip space.
    out.position = vec4f(2.0 * corner.x / extent.x - 1.0,
                         1.0 - 2.0 * corner.y / extent.y, 0.0, 1.0);
    out.instance = f32(ii);
    out.uv = uvs[vi];
    return out;
}

// Maps a pass pixel position into the draw's local space with the inverse
// transform of the record.
fn map_to_local(p: DrawParams, position_px: vec2f) -> vec2f {
    let d = position_px - p.inv_t.xy;
    return vec2f(p.inv.x * d.x + p.inv.z * d.y,
                 p.inv.y * d.x + p.inv.w * d.y);
}

// IEC 61966-2-1 transfer function, the encoder of the CPU Color
// conversion this pipeline's output must match exactly once.
fn srgb_encode_channel(x: f32) -> f32 {
    let v = clamp(x, 0.0, 1.0);
    if (v <= 0.0031308) {
        return 12.92 * v;
    }
    return 1.055 * pow(v, 1.0 / 2.4) - 0.055;
}

fn srgb_encode3(c: vec3f) -> vec3f {
    return vec3f(srgb_encode_channel(c.r), srgb_encode_channel(c.g),
                 srgb_encode_channel(c.b));
}
