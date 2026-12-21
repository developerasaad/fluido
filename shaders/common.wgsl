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
// transform of the record: the inverse 2x2 applied to the position, then the
// inverse translation (the affine constant of the inverse mapping) added.
// Subtracting the constant before the matrix would apply the translation
// twice and displace every translated shape.
fn map_to_local(p: DrawParams, position_px: vec2f) -> vec2f {
    return vec2f(p.inv.x * position_px.x + p.inv.z * position_px.y,
                 p.inv.y * position_px.x + p.inv.w * position_px.y)
        + p.inv_t.xy;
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

// The matching decoder of an sRGB-encoded imported surface (the
// external-backdrop seed of composite.wgsl); the inverse of
// srgb_encode_channel within the encoded range.
fn srgb_decode_channel(x: f32) -> f32 {
    let v = clamp(x, 0.0, 1.0);
    if (v <= 0.04045) {
        return v / 12.92;
    }
    return pow((v + 0.055) / 1.055, 2.4);
}

fn srgb_decode3(c: vec3f) -> vec3f {
    return vec3f(srgb_decode_channel(c.r), srgb_decode_channel(c.g),
                 srgb_decode_channel(c.b));
}

// Records of the material passes. MatShape maps one grouped shape into
// its local space (the same inverse-transform record DrawParams carries);
// MatParams carries the numeric material description of one material draw
// (glass.wgsl consumes them through the material bind group).
struct MatShape {
    // Local-space rectangle of the shape: x0, y0, x1, y1.
    bounds: vec4f,
    // kind (0 rect, 1 rounded, 2 ellipse), corner radius, pixel scale of
    // the local space, spare.
    shape: vec4f,
    // Inverse 2x2 of the shape transform, columns packed x,y and z,w.
    inv: vec4f,
    // xy = inverse translation; zw = extent of the pass in pixels.
    inv_t: vec4f,
};

struct MatParams {
    // Tint color, linear premultiplied.
    color: vec4f,
    // blur sigma px, tint weight, material opacity, optical edge width px.
    mat: vec4f,
    // max offset px, dispersion separation px, highlight, edge darkening.
    optics: vec4f,
    // shadow: offset y px, sigma px, max alpha, spare.
    shadow: vec4f,
    // shape_start (index into the shapes array), shape_count,
    // merge distance px, material kind (0 solid, 1 frost, 2 glass).
    group: vec4f,
    // Capture region in target pixels: x0, y0, x1, y1.
    capture: vec4f,
};

// Local-space signed distance of an axis-aligned primitive (the one
// analytic SDF shared by the plain draw shaders and the material pass).
// `shape` carries kind (0 rect, 1 rounded, 2 ellipse), corner radius and
// the local pixel scale.
fn shape_local_distance(bounds: vec4f, shape: vec4f, local: vec2f) -> f32 {
    let extent = vec2f((bounds.z - bounds.x) * 0.5, (bounds.w - bounds.y) * 0.5);
    let center = vec2f((bounds.z + bounds.x) * 0.5, (bounds.w + bounds.y) * 0.5);
    let d = local - center;
    let kind = shape.x;
    if (kind == 0.0) {
        let q = abs(d) - extent;
        return length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0);
    }
    if (kind == 1.0) {
        let r = clamp(shape.y, 0.0, min(extent.x, extent.y));
        let q = abs(d) - extent + vec2f(r);
        return length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0) - r;
    }
    // Ellipse: normalized radial distance scaled by the minor semi-axis;
    // exact for circles and a bounded approximation otherwise.
    let nd = length(d / max(extent, vec2f(1e-9)));
    return (nd - 1.0) * min(extent.x, extent.y);
}

// Reciprocal-luminance weights of the W3C relative-luminance definition
// (the BT.601 luma is used only for material statistics).
fn luma(c: vec3f) -> f32 {
    return dot(c, vec3f(0.299, 0.587, 0.114));
}

fn luminance_relative(c: vec3f) -> f32 {
    return dot(c, vec3f(0.2126, 0.7152, 0.0722));
}
