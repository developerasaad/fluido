// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Compositing shaders: the isolated opacity group draw onto the scene and
// the single output conversion of the persistent scene into a target.
// Composited with common.wgsl.

@fragment
fn fs_layer(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let layer = textureSampleLevel(source_texture, source_sampler, fs_in.uv, 0.0);
    // One isolated composite of the whole layer at the group opacity.
    return layer * p.color.a;
}

@fragment
fn fs_output(fs_in: VsOut) -> @location(0) vec4f {
    let p = params[u32(fs_in.instance)];
    let c = textureSampleLevel(source_texture, source_sampler, fs_in.uv, 0.0);
    let mode = p.shape.x;
    if (mode == 0.0) {
        // Straight-alpha sRGB-encoded target: unassociate, encode once.
        let a = c.a;
        let unassociated = select(vec3f(0.0), c.rgb / max(a, 1e-6), a > 1e-6);
        return vec4f(srgb_encode3(unassociated), a);
    }
    if (mode == 1.0) {
        // Premultiplied sRGB-encoded target: unassociate, encode once,
        // reassociate in the encoded space.
        let a = c.a;
        let unassociated = select(vec3f(0.0), c.rgb / max(a, 1e-6), a > 1e-6);
        let encoded = srgb_encode3(unassociated);
        return vec4f(encoded * a, a);
    }
    if (mode == 2.0) {
        // Opaque target: scene over the background color, alpha one.
        let composed = c.rgb + p.color.rgb * (1.0 - c.a);
        return vec4f(srgb_encode3(composed), 1.0);
    }
    if (mode == 3.0) {
        // Straight-alpha linear target: unassociate the premultiplied
        // scene color; no transfer conversion happens.
        let a3 = c.a;
        let un3 = select(vec3f(0.0), c.rgb / max(a3, 1e-6), a3 > 1e-6);
        return vec4f(un3, a3);
    }
    // Premultiplied linear target (mode 4) is stored as-is.
    return c;
}
