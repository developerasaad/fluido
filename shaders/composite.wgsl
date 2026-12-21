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

// The single output conversion body shared by the RGBA and BGRA entry
// points (an entry point cannot be the target of a call in WGSL, so the
// two store orders wrap one plain function).
fn output_converted(fs_in: VsOut) -> vec4f {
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

// The RGBA-store entry point of the output conversion.
@fragment
fn fs_output(fs_in: VsOut) -> @location(0) vec4f {
    return output_converted(fs_in);
}

// Native Wayland swapchain targets: the same single output conversion
// with the red/blue channels swapped into the wl ARGB8888 memory order
// (BGRA). No second transfer conversion happens anywhere.
@fragment
fn fs_output_bgra(fs_in: VsOut) -> @location(0) vec4f {
    return output_converted(fs_in).bgra;
}

// External-backdrop seeding of the composited mode
// (ARCHITECTURE.txt section 7.2): the authorized imported backdrop is an
// sRGB-encoded premultiplied BGRA surface (the granted lease declares its
// encoding). The seed decodes it once into the scene's linear premultiplied
// space; the frame's ordinary passes then composite over it and the output
// conversion replaces the granted region exactly once. (Named distinctly
// from the blur-chain's fs_seed: every shader file composes one module.)
@fragment
fn fs_external_seed(fs_in: VsOut) -> @location(0) vec4f {
    let c = textureSampleLevel(source_texture, source_sampler, fs_in.uv, 0.0);
    let decoded = srgb_decode3(c.bgr);
    return vec4f(decoded, c.a);
}
