# Fluido

Fluido is a native retained-mode UI framework and GPU rendering engine for
the Linux desktop, written in C++23 with Dawn Native on Vulkan and a
Wayland-first native host. It is designed for native applications,
desktop shells and compositor-embedded interfaces that use the same view,
layout, material, text, input and animation systems.

The framework is in active development on the `next` branch. The current
build implements the foundation domain (logical geometry, affine
transforms with checked inversion, linear-premultiplied color with
explicit sRGB boundaries and contrast measurement, monotonic time values,
generation-checked identity handles, the `Result<T>` error contract), the
graphics engine (CPU-side recording of display lists through `Painter`
with scoped clips, transforms, opacity, isolated groups and explicit
material groups; analytic coverage for the common shapes; scale-aware
rasterization for general path fills and strokes; image resources with a
linear-premultiplied upload boundary; scene damage tracking with partial
redraw; a Dawn Native (Vulkan) renderer with headless targets, explicit
readback and debug luminance statistics), the animation domain (a
closed-form damped spring solver across all damping regimes, duration
curves, checked animation specifications and motion presets, a timeline
with retargeting velocity carry and settling, transactions with nesting
precedence and reduced-motion resolution) and the appearance domain (the
resolved palette, density, radii, spacing and text-style tokens, the
contrast-protected material recipes with the optical strength response,
and the reduced-transparency/increased-contrast enforcement). The text
stack, view system, native Wayland host and controls arrive in later
implementation phases; see `docs/ARCHITECTURE.txt`, `docs/DESIGN.txt`
and `docs/IMPLEMENTATION.txt` for the authoritative specifications.

## Build and test

The build targets Debian 13 (trixie) x86_64 with GCC (C++23), CMake 3.25+
and Ninja:

```sh
./scripts/dependencies.sh --install --suite foundation  # toolchain only
./scripts/build.sh --preset ci-release                  # library + tests
./scripts/test.sh --suite foundation --preset ci-release
```

The library suite runs the focused foundation unit tests, the animation
and appearance unit tests, the graphics tests (display-list, damage and
rasterizer unit tests plus the GPU render fixture and the GPU material
laboratory driving the real renderer and comparing readback pixels
against analytical expectations), the static include/domain boundary
check (with its negative fixture), the shared-library export contract
and an installed-package consumer check. A sanitizer configuration
(`--preset ci-sanitize`) runs the same tests under ASan/UBSan. The GPU
fixture requires a working Vulkan adapter (CI uses llvmpipe/lavapipe).
The Phase 0 dependency and native-feasibility probe fixtures under
`probes/` build separately with `scripts/build.sh --project probes` and
validate the pinned Dawn/Vulkan stack and Wayland presentation; see
`docs/TASKS.txt` for their status.

## Status and limitations

The toolkit is not complete: the foundation, graphics, animation and
appearance domains are implemented. There is no text system, widget set,
native window host or package release yet, and nothing here claims any
proprietary platform's private implementation. The `main` branch preserves the historical
immediate-mode port unchanged; it is a study reference, not the product.

## Licensing

First-party Fluido material is licensed under the Fluido Software License
1.0 (`LICENSE.txt`); see `NOTICE` for the ownership map, third-party licenses
and the terms of retained historical material. The repository is
source-available; it is not open source under the OSI definition.
