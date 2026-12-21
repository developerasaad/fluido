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
precedence and reduced-motion resolution), the appearance domain (the
resolved palette, density, radii, spacing and text-style tokens, the
contrast-protected material recipes with the optical strength response,
and the reduced-transparency/increased-contrast enforcement), the text
engine (Fontconfig discovery, FreeType rasterization, HarfBuzz shaping
per bidi/coverage segment, ICU segmentation and grapheme-aware caret
mapping, an immutable `TextLayout`, the glyph atlas pipeline, and the
`TextBuffer` editing model with undo/redo and IME composition), the
retained view system (`View`/`Container` with a checked view tree,
Stack/Overlay/Panel/Label/Divider layout, typed input routing, focus
traversal), the runtime (surfaces, the prepared-frame state machine, the
deterministic headless host, the editing session and the host-services
contracts), the semantic accessibility model (immutable snapshots, typed
roles/states/actions, checked dispatch), the native Wayland host
(multi-window applications, translucent windows, native popups, the
layer-shell panel, seat/keyboard repeat, clipboard, drag-and-drop,
text-input-v3 IME, preferences, and the AT-SPI provider over GDBus) and
the opt-in trusted-embedding route (Dawn device adoption, same-device
composited rendering over a granted backdrop, and the external DMA-BUF
import contract). The complete initial control set and the native
playground arrive with the later phases; see
`docs/ARCHITECTURE.txt`, `docs/DESIGN.txt` and `docs/IMPLEMENTATION.txt`
for the authoritative specifications.

## Build and test

The build targets Debian 13 (trixie) x86_64 with GCC (C++23), CMake 3.25+
and Ninja:

```sh
./scripts/dependencies.sh --install   # toolchain and system packages
./scripts/build.sh --preset ci-release
./scripts/test.sh --suite all --preset ci-release
```

One release build serves the whole pipeline: the aggregate suite runs
the ctest suite of every implemented domain (foundation through runtime,
including the GPU render/material/embedding fixtures), the static
include/domain boundary check with its negative fixture, and the native
integration suites on a headless labwc compositor (the real application
windows, popup, layer-shell panel, virtual-input keyboard with the
compositor repeat policy, IME through the compositor's input method,
drag-and-drop from a distinct foreign client, external clipboard
exchange, output scales 1.5 and 2, idle frame-schedule discipline and
the compositor disconnection teardown), plus the AT-SPI accessibility
suite driven by an independent GDBus client process. A sanitizer
configuration (`--preset ci-sanitize`) runs the same foundation suite
under ASan/UBSan. `scripts/capture.sh` renders and validates the
snapshot gallery (deterministic offscreen scenes, the compositor-
integrated captures of the native suite, and the trusted-backdrop
composited render of the embedding fixture, all described by one
manifest). The GPU fixtures require a working Vulkan adapter (CI uses
llvmpipe/lavapipe).

Validation runs are dispatched manually from the repository's Actions
page (workflow "Fluido validation"): `development` runs everything above
and produces the testing ZIP, `full` additionally runs the separately
instrumented ASan/UBSan build, and `hardware` runs the hardware
diagnostics and the independent DMA-BUF interop fixture. Pushes never
start validation.

## The ready-to-run testing package

Each development validation run publishes a `fluido-linux-x86_64`
artifact: a self-contained ZIP built from the validated commit. Download
it from the run's artifact list, extract it and run:

```sh
unzip fluido-linux-x86_64.zip
cd fluido-linux-x86_64
./run.sh
```

`run.sh` checks the runtime prerequisites (reporting the Debian package
that provides anything missing), resolves the shipped `libfluido.so`
relative to the package and runs the shipped CPU, text and GPU test
groups; it regenerates the offscreen snapshot gallery on the machine and
reports the independent DMA-BUF interop fixture as PROVEN or PENDING
HARDWARE VALIDATION. No rebuild, no compiler, no root privileges. The
package also ships the interactive demonstration:

```sh
./bin/fluido-demo         # inside a Wayland session
./bin/fluido-diagnostics  # GPU, Wayland, frame-timing and a11y report
```

The package targets Debian 13 compatible Linux x86-64 systems; no
universal Linux portability is claimed. See the `README.txt` inside the
package for the compositor-fixture safety notes.

## Status and limitations

The toolkit is not complete: the native Wayland host and the trusted
embedding route are implemented and validated on a controlled headless
compositor in CI, but the complete initial control set (Button, Toggle,
Slider, TextField, Menu), the native playground and full hardware
validation arrive with the later phases. External DMA-BUF
interoperability with an independent Vulkan producer/consumer is a
recorded hardware-only gate; the runnable fixture ships in the testing
package. Nothing here claims any proprietary platform's private
implementation. The `main` branch preserves the historical
immediate-mode port unchanged; it is a study reference, not the product.

## Licensing

First-party Fluido material is licensed under the Fluido Software License
1.0 (`LICENSE.txt`); see `NOTICE` for the ownership map, third-party licenses
and the terms of retained historical material. The repository is
source-available; it is not open source under the OSI definition.
