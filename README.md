# Fluido

Fluido is a native C++23 UI toolkit with a custom GPU renderer and an
immediate-mode API, in the style of Apple's Liquid Glass. It is a port of
[the upstream reference](https://github.com/MasterKPG/rust-glass)
(rust-glass v0.4.0, commit `92ca11a5902f4804cac4dda4d287b0f44c18914d`),
preserving its architecture, materials, widget set and rendering behavior
while being a standalone C++ library with no Rust runtime dependency.

You describe the whole interface every frame in `App::update`. Widgets return
a `Response` that tells you whether they were clicked or changed. Glass
controls bend, blur and tint whatever is drawn behind them, including other
glass.

```cpp
#include <fluido/fluido.hpp>

using namespace fluido;

struct Hello : App {
    float volume = 0.3f;

    void update(Context& ctx, const FrameInfo&) override {
        Ui ui(ctx, ctx.layer(Id::make("page"), Order::Content),
              Id::make("page"), ctx.screen.shrink(24.0f));
        ui.heading("Hello");
        Slider slider(&volume, 0.0f, 1.0f);
        ui.add(slider);
        Button reset("Reset");
        reset.prominent();
        if (ui.add(reset).clicked) {
            volume = 0.5f;
        }
    }
};

int main() {
    Hello app;
    auto result = run(Options{.title = "Hello"}, app);
    return result ? 0 : 1;
}
```

## Port status

The library is ported: geometry, color, animation, theme, material, input,
text, icons, the paint command stream, the renderer pass planner, the Dawn
renderer, the window context and layout, every widget module, the SDL3 host
and the headless host, the native accessibility adapters (AT-SPI, UI
Automation, NSAccessibility) and the complete showcase with its headless
capture, preview, motion and frame-budget tools. Verification in continuous
integration is tracked per milestone in `TASKS.md`; items still in progress
there (differential pixel comparison against the reference, benchmark
comparison, full-stack package) are not yet verified end to end.

## Architecture

- Immediate-mode UI runtime: layout regions, stable widget ids, typed state
  memory, focus, hit testing, drag and drop, popups, morphing.
- A paint command stream (shapes, glyphs, sprites, glass) consumed by a
  custom renderer on [Dawn](https://dawn.googlesource.com/dawn/) (native
  WebGPU): Vulkan on Linux/Windows, Metal on macOS, D3D12 on Windows.
- The original WGSL shaders, unchanged: glass refracts and blurs its actual
  backdrop, including other glass, through a tent-filter mip chain.
- Scene persistence with damage tracking: only the part of the window that
  changed is redrawn, grown to cover every glass element that sees it.
- Springs everywhere: every motion can be interrupted or retargeted without
  a jump; frame-rate independent exact integration.
- Text through HarfBuzz, FreeType and ICU with platform font discovery;
  icons rasterized from vector paths on demand.
- Headless host for tests and screenshots.

## Dependencies

HarfBuzz, FreeType, ICU, SDL3 and Dawn are required; exact pins are set in
`cmake/dependencies.cmake` (the CMake configure step fetches and builds
them). Everything else (path rasterization, springs, layout, damage
tracking) is in-tree.

## Build and test

    ./scripts/dependencies.sh --install   # check/install pinned prerequisites
    ./scripts/build.sh --release
    ./scripts/test.sh

CMake and Ninja drive everything; the shell scripts are the pipeline and
GitHub Actions only orchestrates them. The showcase binary lands in
`build/release/examples/showcase/showcase`:

    ./scripts/capture.sh                 # render every page headless to PNG

Consumers can use Fluido either as a subdirectory:

```cmake
add_subdirectory(external/fluido)
target_link_libraries(my_app PRIVATE fluido::fluido)
```

or as an installed package:

```cmake
find_package(Fluido CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE fluido::fluido)
```

Options: `FLUIDO_BUILD_EXAMPLES`, `FLUIDO_BUILD_TESTS`.

## Platform support

Linux (Vulkan), Windows (D3D12 or Vulkan) and macOS (Metal) are the target
platforms, matching the upstream reference. CI builds and tests all three;
headless rendering runs on Mesa's software Vulkan (lavapipe) on Linux.
Continuous-integration status is recorded in `TASKS.md` per milestone.

## License

MIT OR Apache-2.0, following the upstream project. Fluido port work by
Asaad Khan. Upstream rust-glass is Copyright (c) 2026 Mohammad Amara. See
`LICENSE-MIT` and `LICENSE-APACHE`.
