// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The material pass shader: one draw covers the frost/glass (or
// shadow-carrying solid) over the blurred backdrop capture, in premultiplied
// linear light. The optical approach is Fluido's own design
// (DESIGN.txt 7.4): a smooth-union SDF field of the shape (or the explicit
// material group), a bounded refraction displacement across the optical
// edge band, the diffused backdrop mixed with the protective tint, a
// restrained highlight and darker edge along the fixed scene-light
// direction, and a soft SDF shadow under the shape. The smooth-union form
// and the logistic shadow follow techniques studied in the MIT/Apache-2.0
// rust-glass shader set (research/rendering.txt RUSTGLASS-SHADERS); the
// parameterization and values are Fluido's.

@group(2) @binding(0)
var<storage, read> mat_params: array<MatParams>;
@group(2) @binding(1)
var<storage, read> mat_shapes: array<MatShape>;

// Local-space signed distance of one shape record (shared with the plain
// draw shaders through common.wgsl's shape_local_distance). The inverse
// mapping applies the inverse 2x2 to the position and then adds the
// inverse translation (the affine constant), matching map_to_local.
fn shape_px_distance(s: MatShape, q: vec2f) -> f32 {
    let local = vec2f(s.inv.x * q.x + s.inv.z * q.y,
                      s.inv.y * q.x + s.inv.w * q.y)
        + vec2f(s.inv_t.x, s.inv_t.y);
    let d = shape_local_distance(s.bounds, s.shape, local);
    return d / max(s.shape.z, 1e-6);
}

// Smooth-union field of the material's shapes (DESIGN.txt 7.5): far
// apart behaves as separate shapes; within the merge distance the
// coverage merges continuously. k = merge distance in pixels.
fn material_field(m: MatParams, q: vec2f) -> f32 {
    let start = u32(m.group.x);
    let count = u32(m.group.y);
    let k = max(m.group.z, 0.001);
    var d = shape_px_distance(mat_shapes[start], q);
    for (var i = 1u; i < count; i++) {
        let b = shape_px_distance(mat_shapes[start + i], q);
        let h = clamp(0.5 + 0.5 * (b - d) / k, 0.0, 1.0);
        d = mix(b, d, h) - k * h * (1.0 - h);
    }
    return d;
}

// Outward gradient of the field by central differences; stable for every
// supported shape kind (an exact ellipse SDF is not required).
fn material_normal(m: MatParams, p: vec2f) -> vec2f {
    let h = 0.75;
    let dx = material_field(m, p + vec2f(h, 0.0)) -
             material_field(m, p - vec2f(h, 0.0));
    let dy = material_field(m, p + vec2f(0.0, h)) -
             material_field(m, p - vec2f(0.0, h));
    let n = vec2f(dx, dy);
    let len = length(n);
    return select(vec2f(0.0, -1.0), n / len, len > 1e-5);
}

// Fixed scene-light direction of Fluido's authored optical separation
// (DESIGN.txt 7.3): upper-left in surface coordinates.
const kLightDirection = vec2f(-0.6, -0.8);

fn aa_coverage(d: f32) -> f32 {
    // Slightly wider than one pixel, which hides the stair steps of
    // nearly straight edges.
    return 1.0 - smoothstep(-0.72, 0.72, d);
}

// The diffused backdrop at target pixel q, read from the capture region
// (MatParams.capture) with explicit edge clamping: no read outside the
// granted region.
fn backdrop_sample(m: MatParams, q: vec2f, extra: vec2f) -> vec4f {
    let origin = vec2f(m.capture.x, m.capture.y);
    let size = vec2f(m.capture.z - m.capture.x, m.capture.w - m.capture.y);
    let clamped = clamp(q + extra, origin, origin + size);
    let uv = (clamped - origin) / max(size, vec2f(1.0));
    return textureSampleLevel(source_texture, source_sampler,
                              clamp(uv, vec2f(0.0), vec2f(1.0)), 0.0);
}

@fragment
fn fs_material(fs_in: VsOut) -> @location(0) vec4f {
    // The draw record's spare uv.x carries this draw's index into the
    // material parameter array (the two arrays have independent counts).
    let p = params[u32(fs_in.instance)];
    let m = mat_params[u32(p.uv.x)];
    let pixel = fs_in.position.xy;

    let d = material_field(m, pixel);
    let coverage = aa_coverage(d);

    // Shadow under the material: the field offset along y, softened by a
    // logistic of the distance. Black premultiplied, visible only where
    // the material itself is not opaque.
    var under = vec4f(0.0);
    if (m.shadow.z > 0.0 && coverage < 1.0) {
        let ds = material_field(m, pixel - vec2f(0.0, m.shadow.y));
        let soft = 1.0 / (1.0 + exp(ds / max(m.shadow.x * 0.38, 0.1)));
        let sa = clamp(m.shadow.z * soft, 0.0, 1.0);
        under = vec4f(0.0, 0.0, 0.0, sa);
    }

    if (coverage <= 0.0) {
        return under;
    }

    let n = material_normal(m, pixel);
    let opacity = m.mat.z;
    let kind = m.group.w;

    if (kind == 2.0) {
        // Glass: bounded refraction across the optical edge band. The
        // envelope is a smoothstep of the normalized inside depth; the
        // displacement samples the backdrop from further inside near the
        // rim (the lensing behavior of DESIGN.txt 7.4).
        let edge_width = m.mat.w;
        let t = clamp(1.0 + d / max(edge_width, 1.0), 0.0, 1.0);
        let envelope = t * t * (3.0 - 2.0 * t);
        let displacement = m.optics.x * envelope;
        let q = pixel - n * displacement;

        var backdrop: vec4f;
        if (m.optics.y > 0.0) {
            // Optional chromatic dispersion (off by default): the red and
            // blue channels sample at a small separation across the
            // normal within the same band envelope.
            let channel = m.optics.y * envelope;
            backdrop = backdrop_sample(m, q, n * channel);
            let mid = backdrop_sample(m, q, vec2f(0.0));
            let low = backdrop_sample(m, q, -n * channel);
            backdrop = vec4f(backdrop.r, mid.g, low.b, mid.a);
        } else {
            backdrop = backdrop_sample(m, q, vec2f(0.0));
        }

        // Protective tint in linear light with the bounded local
        // luminance adaptation (DESIGN.txt 4.4): extreme local backdrops
        // raise the tint weight by at most 0.25, smoothly.
        var weight = m.mat.y;
        if (backdrop.a > 0.5) {
            let straight = backdrop.rgb / max(backdrop.a, 1e-4);
            let deviation = abs(luma(straight) - 0.5) * 2.0;
            let protect = smoothstep(0.75, 1.0, deviation) * 0.25;
            weight = min(weight + protect, 0.94);
        }

        var rgb = mix(backdrop.rgb, m.color.rgb, weight);
        let alpha = mix(backdrop.a, 1.0, weight);

        // Optical separation along the fixed light direction: a
        // restrained highlight on the near rim, a darker edge on the far
        // rim, both inside the same envelope.
        let facing_light = max(dot(n, kLightDirection), 0.0);
        let away_light = max(dot(n, -kLightDirection), 0.0);
        let highlight = clamp(m.optics.z * facing_light * envelope, 0.0, 1.0);
        let darkening = clamp(m.optics.w * away_light * envelope, 0.0, 1.0);
        rgb = mix(rgb, vec3f(1.0) * alpha, highlight);
        rgb = mix(rgb, vec3f(0.0), darkening);

        let a = coverage * alpha * opacity;
        let material = vec4f(rgb * opacity, a);
        return material + under * (1.0 - a);
    }

    if (kind == 1.0) {
        // Frost: diffusion and tint only, no optical edge.
        let backdrop = backdrop_sample(m, pixel, vec2f(0.0));
        var weight = m.mat.y;
        if (backdrop.a > 0.5) {
            let straight = backdrop.rgb / max(backdrop.a, 1e-4);
            let deviation = abs(luma(straight) - 0.5) * 2.0;
            let protect = smoothstep(0.75, 1.0, deviation) * 0.25;
            weight = min(weight + protect, 0.94);
        }
        let rgb = mix(backdrop.rgb, m.color.rgb, weight);
        let alpha = mix(backdrop.a, 1.0, weight);
        let a = coverage * alpha * opacity;
        let material = vec4f(rgb * opacity, a);
        return material + under * (1.0 - a);
    }

    // Shadow-carrying solid: the flat color at full material coverage.
    let a = coverage * opacity;
    let material = vec4f(m.color.rgb * opacity, a);
    return material + under * (1.0 - a);
}
