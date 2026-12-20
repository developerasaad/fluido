// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Draw shaders: analytic shape coverage, rasterized path/stroke masks,
// image draws and the damage clear write. Composited with common.wgsl.

fn shape_distance(p: DrawParams, local: vec2f) -> f32 {
    return shape_local_distance(p.bounds, p.shape, local);
}

@fragment
fn fs_shape(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let local = map_to_local(p, fs_in.position.xy);
    let d = shape_distance(p, local);
    // One-pixel antialiasing in local units through the pixel scale.
    let coverage = clamp(0.5 - d * p.shape.z, 0.0, 1.0);
    return p.color * coverage;
}

@fragment
fn fs_mask(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let coverage = textureSampleLevel(source_texture, source_sampler, fs_in.uv, 0.0).r;
    return p.color * coverage;
}

@fragment
fn fs_image(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let texel = textureSampleLevel(source_texture, source_sampler,
                                    clamp(fs_in.uv, vec2f(0.0), vec2f(1.0)), 0.0);
    return texel * p.color;
}

@fragment
fn fs_clear(fs_in: VsOut) -> @location(0) vec4f {
    return vec4f(0.0);
}

// Glyph draws: the atlas uv rect rides in the spare `uv` slot of the
// record; the fragment samples the premultiplied atlas texel and modulates
// by the draw color (coverage uploads carry the coverage in every channel).
@vertex
fn vs_glyph(@builtin(vertex_index) vi: u32,
            @builtin(instance_index) ii: u32) -> VsOut {
    let p = params[ii];
    let corner = p.quad[vi];
    let extent = p.inv_t.zw;
    var uvs = array<vec2f, 4>(vec2f(0.0, 0.0), vec2f(1.0, 0.0),
                              vec2f(0.0, 1.0), vec2f(1.0, 1.0));
    var out: VsOut;
    out.position = vec4f(2.0 * corner.x / extent.x - 1.0,
                         1.0 - 2.0 * corner.y / extent.y, 0.0, 1.0);
    out.instance = f32(ii);
    out.uv = mix(p.uv.xy, p.uv.zw, uvs[vi]);
    return out;
}

@fragment
fn fs_glyph(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let texel = textureSampleLevel(source_texture, source_sampler,
                                    fs_in.uv, 0.0);
    return texel * p.color;
}
