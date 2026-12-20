// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Blur-chain shaders of the material passes: the backdrop seed (the
// captured scene composited over the render background for opaque
// targets; identity when the background alpha is zero), the tent-filter
// downsample and the accumulating upsample of the dual-filter chain.
// Composited with common.wgsl. The tent kernel and the 0.5/0.5 accumulate
// form follow the MIT/Apache-2.0 rust-glass blur.wgsl downsample idea
// (research/rendering.txt RUSTGLASS-SHADERS); both stages preserve a
// constant input exactly (weights sum to one) and filter premultiplied
// linear color, so alpha is filtered with the color.

// The second sampled texture of the blur bind group (binding 2). The
// downsample and seed stages do not reference it; their bind groups still
// provide a valid view in the slot.
@group(1) @binding(2)
var second_texture: texture_2d<f32>;

// Backdrop seed: the capture region's copy of the scene composited over
// the render background in linear premultiplied space. p.bounds carries
// the capture region in target pixels and p.inv_t.xy the target extent, so
// capture texel (x, y) reads scene texel (origin + (x, y)) exactly. With a
// zero-alpha background this is the raw scene copy (transparent targets
// sample their own preceding content only).
@fragment
fn fs_seed(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let capture_px = fs_in.position.xy;
    let scene_px = vec2i(vec2f(p.bounds.x, p.bounds.y) + capture_px);
    let scene = textureLoad(source_texture, scene_px, 0);
    let a = scene.a;
    return vec4f(scene.rgb + p.color.rgb * (1.0 - a),
                 a + p.color.a * (1.0 - a));
}

// Tent-filter downsample: four bilinear corner taps weighted against the
// center tap, normalized to one. A constant input maps to itself.
@fragment
fn fs_downsample(fs_in: VsOut) -> @location(0) vec4f {
    let texel = 1.0 / vec2f(textureDimensions(source_texture));
    var c = textureSampleLevel(source_texture, source_sampler,
                               fs_in.uv, 0.0) * 4.0;
    c += textureSampleLevel(source_texture, source_sampler,
                            fs_in.uv + texel * vec2f(-1.0, -1.0), 0.0);
    c += textureSampleLevel(source_texture, source_sampler,
                            fs_in.uv + texel * vec2f( 1.0, -1.0), 0.0);
    c += textureSampleLevel(source_texture, source_sampler,
                            fs_in.uv + texel * vec2f(-1.0,  1.0), 0.0);
    c += textureSampleLevel(source_texture, source_sampler,
                            fs_in.uv + texel * vec2f( 1.0,  1.0), 0.0);
    return c / 8.0;
}

// Accumulating upsample: a four-tap tent of the coarse accumulated level
// (second_texture) around the position. Repeated over the chain, each
// level widens the diffusion by about one coarse texel (the level count
// sets the reach) while a constant input stays constant; the fine detail
// level lives in the down chain.
@fragment
fn fs_upsample(fs_in: VsOut) -> @location(0) vec4f {
    let texel = 1.0 / vec2f(textureDimensions(second_texture));
    var c = textureSampleLevel(second_texture, source_sampler,
                               fs_in.uv + texel * vec2f(-0.5, -0.5), 0.0);
    c += textureSampleLevel(second_texture, source_sampler,
                            fs_in.uv + texel * vec2f( 0.5, -0.5), 0.0);
    c += textureSampleLevel(second_texture, source_sampler,
                            fs_in.uv + texel * vec2f(-0.5,  0.5), 0.0);
    c += textureSampleLevel(second_texture, source_sampler,
                            fs_in.uv + texel * vec2f( 0.5,  0.5), 0.0);
    return c / 4.0;
}
