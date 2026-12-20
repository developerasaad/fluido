// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Small-area luminance statistics of one region of interest: the mean and
// standard deviation of the BT.601 luma over an 8x8 grid, following the
// statistics-shader idea of the MIT/Apache-2.0 rust-glass stats.wgsl
// (research/rendering.txt RUSTGLASS-SHADERS). This is the explicit
// debug/headless measurement path of the material phase: it is run only by
// the renderer's luminance readback, never by a normal frame, so it never
// blocks UI updates (IMPLEMENTATION.txt 9.1 availability policy).

struct LuminanceInfo {
    // Region of interest in target pixels: x0, y0, x1, y1.
    roi: vec4f,
    // Size of the measured texture in pixels; padding keeps the uniform
    // record at the 32-byte stride the CPU mirror writes.
    tex_size: vec2f,
    pad: vec2f,
};

struct LuminanceStat {
    mean: f32,
    deviation: f32,
};

@group(3) @binding(0)
var<uniform> info: LuminanceInfo;
@group(3) @binding(1)
var<storage, read_write> stats: array<LuminanceStat>;
@group(3) @binding(2)
var measured: texture_2d<f32>;
@group(3) @binding(3)
var measured_sampler: sampler;

const kGrid: i32 = 8;

@compute @workgroup_size(1)
fn fs_luminance() {
    let roi = info.roi;
    let size = max(roi.zw - roi.xy, vec2f(1.0));
    var total = 0.0;
    var squared = 0.0;
    for (var y = 0; y < kGrid; y++) {
        for (var x = 0; x < kGrid; x++) {
            let cell = (vec2f(f32(x), f32(y)) + 0.5) / f32(kGrid);
            let position = clamp(mix(roi.xy, roi.zw, cell),
                                 vec2f(0.5), info.tex_size - vec2f(0.5));
            let texel = textureLoad(measured, vec2i(position), 0);
            let value = luma(texel.rgb);
            total += value;
            squared += value * value;
        }
    }
    let samples = f32(kGrid * kGrid);
    let mean = total / samples;
    stats[0] = LuminanceStat(
        mean, sqrt(max(squared / samples - mean * mean, 0.0)));
}
