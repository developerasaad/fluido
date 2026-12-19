// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Draw shaders: analytic shape coverage, rasterized path/stroke masks,
// image draws and the damage clear write. Composited with common.wgsl.

fn shape_distance(p: DrawParams, local: vec2f) -> f32 {
    let b = p.bounds;
    let extent = vec2f((b.z - b.x) * 0.5, (b.w - b.y) * 0.5);
    let center = vec2f((b.z + b.x) * 0.5, (b.w + b.y) * 0.5);
    let d = local - center;
    let kind = p.shape.x;
    if (kind == 0.0) {
        let q = abs(d) - extent;
        return length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0);
    }
    if (kind == 1.0) {
        let r = clamp(p.shape.y, 0.0, min(extent.x, extent.y));
        let q = abs(d) - extent + vec2f(r);
        return length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0) - r;
    }
    // Ellipse: normalized radial distance scaled by the minor semi-axis;
    // exact for circles and a bounded approximation otherwise.
    let nd = length(d / max(extent, vec2f(1e-9)));
    return (nd - 1.0) * min(extent.x, extent.y);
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
