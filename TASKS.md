# Fluido — milestone tracker

Single concise tracker for the rust-glass to C++ port. Updated at each
coherent checkpoint. Reference: rust-glass v0.4.0, commit
`92ca11a5902f4804cac4dda4d287b0f44c18914d`
(https://github.com/MasterKPG/rust-glass), dual licensed MIT OR Apache-2.0.
Clone it with:

    git clone https://github.com/MasterKPG/rust-glass.git reference
    git -C reference checkout --detach 92ca11a5902f4804cac4dda4d287b0f44c18914d

## Dependency decisions (pinned)

| rust-glass dependency | Fluido replacement | Pin |
| --- | --- | --- |
| wgpu 30 | Dawn native WebGPU (C API) | `scripts/dependencies.sh` pins the Dawn revision |
| winit 0.30.13 | SDL3 + small platform layer | SDL release tarball pinned in `scripts/dependencies.sh` |
| cosmic-text 0.19 / Swash | HarfBuzz + FreeType + ICU + platform font discovery | pinned in `scripts/dependencies.sh` |
| zeno 0.3.3 | built-in SVG path fill/stroke rasterizer (same inputs and coverage model) | in-tree |
| unicode-segmentation 1 | ICU segmentation (grapheme, word, line) and bidi | system ICU |
| accesskit / accesskit_winit | native adapters: UIA (Windows), AT-SPI (Linux), NSAccessibility (macOS) | in-tree |
| arboard 3 | host clipboard through SDL3 | with SDL3 |
| bytemuck | standard-layout GPU structs with static layout assertions | in-tree |
| pollster | Dawn synchronous wait/Tick helper | in-tree |
| log 0.4 | minimal internal diagnostics sink | in-tree |

A normal Fluido build needs no Rust toolchain. Rust is used only by CI
reference-comparison jobs, which build the pinned upstream themselves.

## Milestones

- [x] A1 — Workspace inspected; no Z sync scripts or repo.tar mechanism exist
      in this environment (checked `/home/z/.zcode`, `/home/z/.local`,
      `/usr/local/bin`); git history in the sandbox is the recovery record.
      Recovery status: local repo + remote branch state verified before each
      milestone step.
- [x] A2 — Reference cloned and pinned at `92ca11a` (verified `v0.4.0`).
      Target repository `developerasaad/fluido` verified empty (no branches,
      no commits) before the first push; owner identity confirmed
      (`developerasaad`, id 224515802).
- [x] A3 — Project foundation committed: licenses (upstream MIT/Apache-2.0
      preserved), README, this tracker, .gitignore, CMake package skeleton,
      shell pipeline, Actions workflows.
- [ ] A4 — Baseline reference CI jobs (Rust build/test/capture at the pinned
      SHA) running alongside the C++ jobs.
- [x] B — Foundation ported and tested in CI: geometry, color, material,
      theme, input, animation (all types, constants, formulas; upstream unit
      tests ported). Status: ported; CI verification ongoing.
- [x] C — Text, icon, paint ported: cosmic-text-equivalent pipeline (ICU
      bidi with the L1 reset, UAX #14 word splitting with the ligature
      probe, HarfBuzz shaping at em scale with the full fallback chain,
      word/glyph wrapping with blank handling, L2 reordering, alignment),
      FreeType rasterization with cosmic-text SubpixelBin keys, the atlas
      shelf/grow/reset logic, all 51 icons with a coverage rasterizer
      (nonzero fill + round strokes), and the Painter command stream with
      static WGSL layout assertions. 31 tests pass locally; CI verifying.
- [ ] D — GPU renderer on Dawn: full pass planner, damage tracking, all five
      WGSL shaders byte-identical. Status: the CPU planner (passes, captures,
      damage, auto quality) and all 13 upstream gpu unit tests are ported
      and pass; the Dawn renderer (pipelines, per-pass blur chains,
      half-resolution insides, probes, timestamps, readbacks) is implemented
      against the pinned webgpu.h and compiles against the exact pinned
      Dawn header. First CI compile against real Dawn in flight. Known
      constraint: Dawn's C API does not expose the native timestamp period;
      the renderer uses the common 1 ns period, which matches Vulkan and
      lavapipe (the CI platform), and flags D3D12/Metal timing accuracy as
      an open item for the owner.
- [x] E (context/ui) — Context ported in full: frame loop with the input
      handoff, layer stack with z-raise on click, hit testing with scroll
      arbitration, focus and Tab navigation, state memory with retention,
      animate/animate_bool/animate_vec2, backdrop adaptation with
      hysteresis, morphing, drag and drop payloads, popups, toasts,
      accessibility collection, host commands. Ui ported in full: vertical
      and row layouts with remembered sizes, grid, padding, scopes,
      in-rect, cards, glass panels, text roles, separator, focus ring.
      The upstream context unit tests (topmost layer, tab/space focus,
      glass hysteresis, morph travel) pass. The internal widgets/toast.rs
      port rides along. 32 tests pass locally.
- [x] F — All 22 widget modules ported: button (buttons, groups, split,
      links), checkbox/radio, collapsing, color_picker, dialog (alert,
      modal, sheet), drag_drop (drag source, drop zone, reorder), image,
      list (nav list, sections, table, settings rows), menu (menu items,
      menu button, combo box, context menu), panel, popup (popups,
      tooltips), press, progress (bar, gauge, spinner), scroll (vertical,
      horizontal, both, show_rows virtualization), segmented, slider (drag
      value, stepper), tab_bar, text_edit (selection, undo/redo, clipboard,
      IME composition, password, search), thumb, toast, toggle, window
      (draggable, collapsible). Upstream widget unit tests ported: window
      drag rigidity, scroll (3), text_edit (4). 46 tests pass locally
      (19 foundation without the text stack); CI verifying.
- [ ] G — App host on SDL3, native integration, accessibility adapters.
      Status: the SDL3 host core (window, surface over the native handle,
      event mapping, wheel, keys, text and IME, clipboard, file drops,
      cursor, wake-up, deadline pacing, trace file, DWM title bar colors,
      fit-on-screen) and the headless host are implemented and compile
      against the pinned SDL3; the AT-SPI (GDBus), UI Automation and
      NSAccessibility adapters are ported with the 30 upstream interaction
      tests. CI verification of the adapters in flight; native screen
      reader validation on a real desktop remains outstanding.
- [ ] H — Headless and the complete showcase (main, art, capture, bench).
      Status: Headless is ported (fixed steps, settle, readbacks with row
      padding, partial detection); the showcase is ported in full (app,
      wallpaper/sidebar, 11 pages, stb image decoding, the `--capture`,
      `--preview` and `--motion` renderers, the frame budget with the 15
      percent rule and the counting allocator, and the reference-footage
      tool) and compiles against the public API locally; the showcase CI
      job renders and uploads the captures. A Linux CI job builds and
      captures it now; Windows/macOS full-stack builds carry it.
- [ ] I — Packaging, differential parity, performance comparison, final audit.

## Module coverage inventory (library source)

Every rust-glass library module at the pinned SHA, with ported/verified state.
Counts at `92ca11a`: 13,808 lines of library Rust in 24 modules plus `lib.rs`,
744 lines of WGSL, 45 source unit tests, 30 interaction tests, showcase about
2,985 lines.

| Module | Lines | State |
| --- | --- | --- |
| geometry.rs | 274 | ported |
| color.rs | 156 | ported |
| animation.rs | 290 | ported |
| theme.rs | 164 | ported |
| material.rs | 484 | ported |
| input.rs | 241 | ported |
| text.rs | 575 | ported |
| icon.rs | 134 | ported |
| paint.rs | 638 | ported |
| gpu/mod.rs | 2303 | planner ported with its 13 tests; Dawn renderer implemented, CI compile in flight |
| gpu/*.wgsl (5 files) | 744 | byte-identical, embedded by the build |
| context.rs | 1430 | ported |
| ui.rs | 650 | ported |
| accessibility.rs | 380 | tree collection ported (context); the GDBus/UIA/NSAccessibility adapters are ported, CI verifying |
| app.rs | 764 | SDL3 host core ported with the accessibility adapters wired in |
| headless.rs | 178 | ported |
| widgets/* (22 modules + mod.rs) | 4392 | all 22 ported |
| tests/interaction.rs | 802 | ported with the adapter integration (93 tests run locally) |

## Checkpoint log (latest first)

- The platform font discovery now mirrors the reference's font database
  (fontdb 0.23) exactly instead of approximating it with CoreText,
  DirectWrite and libfontconfig's face list: font files are scanned from
  the platform's directories (fontconfig's directory list on Linux,
  fontdb's fixed folders on macOS and Windows) and parsed from the font's
  own tables — family names from the name table (typographic family first,
  English first, Mac Roman fallback), weight snapped from OS/2 the way
  ttf-parser does, and the monospace flag from the post table. The
  unused `emoji` field is gone. First CI runs of the full stack found and
  fixed: Dawn's C++20 module interface cannot be generated with GCC (the
  capability check is preset to off), Dawn's X11 windowing code needs
  libx11-xcb-dev, the Windows ICU umbrella header `icu.h` needed a
  compatibility include, and the presets now pin the Ninja generator
  (Linux had silently fallen back to make). The frame budget job benches
  the parent commit and the push on the same runner with the original 15
  percent rule; the parity job in reference.yml renders the reference and
  the port on one runner and compares pixels through
  `tests/capture_compare` (`capture.sh --compare`).
- Session resume (workspace survived; local commit `a0f9abf` had the
  showcase pages but an autogenerated message, and its code was never
  compiled): completed the showcase port — `showcase.cpp` (wallpaper,
  sidebar, App implementation), `main.cpp` (the full CLI: --capture,
  --preview, --motion, --quality, --bench, --compare, plus --describe for
  the pipeline), `capture.cpp` (Rig, pages, preview, motion), `bench.cpp`
  (frame budget, 15 percent compare, counting operator new as the port of
  the reference's counting global allocator), `reference.cpp` (the
  reference-footage scenes, target `showcase-reference`) and the CMake
  wiring through public headers only. The interrupted page code was
  verified against upstream and fixed: `Ui::radio` was missing from the
  public API (ported from checkbox.rs), player.cpp lacked the button
  include and a lambda capture, lab.cpp used a wrong spring type,
  feedback.cpp called radio as a free function. All showcase sources
  compile warning-clean against the public headers; the 93 local tests
  still pass. The Linux CI configure failure at `1e01996` was fixed at
  its source: the AT-SPI adapter speaks the D-Bus protocol itself over
  GDBus, so only gio-2.0 is required — the unneeded `atspi` pkg-config
  module (Ubuntu's module is `atspi-2.0` anyway) was dropped and
  `libglib2.0-dev` is provisioned directly. The showcase CI job renders
  `capture.sh` headless on lavapipe and uploads the captures; the
  dependency cache key now pins on `cmake/dependencies.cmake` only, so
  library edits stop rebuilding Dawn. Identity-only differences from the
  reference, kept out of pixel comparisons: the window title
  ("Fluido showcase"), the sidebar subheading ("Fluido") and the About
  collapsing ("Fluido showcase"); the file-drop toast names the path
  where the reference names the decoder error.
- (1e01996) The 30 upstream interaction tests and the native
  accessibility adapters are ported: AT-SPI over GDBus (discovery through
  org.a11y.Bus, the AT-SPI interfaces registered on the a11y bus), UI
  Automation and NSAccessibility in Objective-C++.
- Session resume (workspace was recycled, repository recovered from
  `developerasaad/fluido` at `100e435`): fixed the Linux dependency
  configure failure (Dawn builds its bundled GLFW unless `DAWN_USE_GLFW` is
  off; GLFW is Dawn's own windowing utility, unused because the SDL3 host
  supplies the native handle, and it was the only thing requiring the RandR
  headers) and the Windows configure failure (the AT-SPI link was not gated
  to Linux, so `PkgConfig::FLUIDO_ATSPI` was missing on other platforms).
  Runner provisioning moved from inline workflow steps into
  `scripts/dependencies.sh --install` (the workflows only orchestrate now);
  dependency caches are saved only from successful jobs
  (restore/save split) so a failed configure can no longer poison the
  cache; `package.sh` had a mangled header line, fixed. Test reconciliation:
  the 45 upstream unit tests are now all separate cases (the four context
  tests were bundled into one; `thumb::turning_around_stretches_and_squeezes`,
  `thumb::blob_stretches_and_settles_without_a_wobble`,
  `button::drops_part_completely` and `icon::every_icon_draws_something`
  were missing) — 67 tests run locally, 0 failures. `ButtonGroup` and
  `SplitButton` now hold their item lists by value instead of borrowing a
  caller vector. The README example now matches the real API (`App`
  subclass, `Ui` construction, widget objects, `run` with a lvalue `App&`,
  `std::expected` result) and the premature showcase/accessibility claims
  were replaced by the port-status section. The upstream 30 interaction
  tests, the accessibility adapters and the showcase remain, in that order.
- The app host core and Headless are in: `run` on SDL3 (event loop with
  deadline waits, one window surface per run over the platform handle,
  pointer/keys/text/IME/wheel/drop events, clipboard, cursor shapes, theme
  following title bar through DWM on Windows, `FLUIDO_TRACE`/`FLUIDO_FULL_REDRAW`/`FLUIDO_NO_HALF`
  for the reference's environment variables) and the windowless `Headless`
  host (fixed steps, settle, blocking pixel readback with 256-byte row
  alignment, partial-frame detection). The GPU renderer from the previous
  checkpoint consumes them. Accessibility adapters and the showcase are
  the next milestones.
- The GPU renderer is in: the pass planner, capture merging, tile damage
  tracking and the automatic quality step carry the 13 upstream unit
  tests; the Dawn renderer builds the persistent RGB10A2 scene, per-pass
  mip chains, half-resolution insides, luminance probes and timestamp
  timing on the pinned webgpu.h. The context now reports whether the
  quality adapts on its own.
- Milestone F complete: window, list (nav list, sections, table, settings
  rows), tab bar (thumb blob, masks, warp lens), dialog (alert, modal,
  sheet), color picker, menus (items, menu button, combo box, context
  menu), drag and drop (source, drop zone, reorderable lists), scroll
  areas (wheel smoothing, rubber-band ends, overlay bars, fade masks,
  visible-row virtualization, reveal scrolling) and text fields (grapheme
  and word motion over ICU segmentation, selection spans, undo history,
  clipboard, IME preedit, password dots, search clear button). Ui gained
  the upstream `scope_id`/`in_rect` id-based forms that these widgets
  need. The umbrella header now includes the context, Ui and every widget
  header. 46 text-stack and 19 foundation tests pass locally.
- Build wiring fixed: the widget sources (press, thumb, popup, button,
  controls, panel_and_progress, slider) and the icon rasterizer were never
  compiled by CMake — only through a local g++ one-liner — and the text
  configuration could not configure (install(EXPORT) referenced the
  unexported text dependency interface) nor link (fontconfig missing on
  Linux). Now: widgets and icons are library sources, slider tests run in
  CI, the text stack links through $<BUILD_INTERFACE> with the dependency
  archives installed into the package and the link line reconstructed by
  the package config. 19 foundation and 38 text tests pass locally; the
  with-text package installs and a public-header consumer compiles, links
  and runs. The dependencies CI job is the first to exercise all of this.
- Slider, drag value, stepper and segmented controls ported with their
  interaction tests; checkbox, radio, image, toggle, panel, progress,
  gauge, spinner and collapsing widgets ported; press, thumb, popup and
  button widgets ported (see commits e353b12, 1fab03f, ffd7eae).
- Foundation commit: `.gitignore`, licenses, README, TASKS.md, CMake skeleton,
  `scripts/` pipeline, `.github/workflows/build.yml`, milestone B sources
  (geometry, color, animation, theme, material, input) with ported unit tests.
  Pushed to `developerasaad/fluido` branch `main`.
- Foundation CI green on ubuntu-24.04, windows-2025 and macos-15 (build +
  tests through the `foundation` preset). Windows needed the VsDevCmd
  environment through a batch file; action pins inlined (expressions are not
  allowed in `uses:`).
- Icon module committed with all 51 upstream icons and the rasterizer; the
  upstream `every_icon_draws_something` test passes.
- Text engine committed: discovery (fontconfig/DirectWrite/CoreText),
  FreeType+HarfBuzz+ICU pipeline, TextEngine with layout caching and the
  atlas. The upstream text unit tests pass locally (caret/hit agreement,
  multi-line offsets, final-newline parity, caching).
- Paint layer committed: instance layouts asserted against the WGSL structs,
  Painter ported in full (the with_mask parameter shadowing bug was caught
  by the new paint tests and fixed).
- CI fixes through real runs: action pins must be literal (no expressions in
  `uses:`), the Windows VsDevCmd environment is imported through a temporary
  batch file, the package config uses `configure_package_config_file` (the
  `file(GENERATE)` attempt left `@PACKAGE_INIT@` unexpanded), the package
  staging directory is derived after argument parsing, and the painter text
  paths are gated on `FLUIDO_WITH_TEXT` so the foundation configuration
  links without the text stack.

## Recovery notes

- Workspace: `/home/z/my-project`, branch `main` tracking
  `developerasaad/fluido` (push access through the git credential store;
  the token lives in `.git-credentials`, git-ignored, never committed).
- The platform's original starter commit is preserved on the local branch
  `z-starter` (never pushed).
- Local fast verification without CMake:
  `g++ -std=c++23 -Iinclude -Isrc -Itests -I/usr/include/freetype2 -I/usr/include/harfbuzz src/*.cpp src/text/font_system.cpp src/text/shape.cpp src/text/font_system_linux.cpp src/widgets/*.cpp src/rendering/gpu_planner.cpp tests/*.cpp -lfreetype -lharfbuzz -licuuc -lfontconfig`
  (add `-DFLUIDO_WITH_TEXT=0` to check the foundation configuration). All
  93 tests pass locally (the full stack minus the Dawn renderer and the
  SDL host, which need the fetched dependencies). Showcase sources:
  `g++ -std=c++23 -fsyntax-only -Wall -Wextra -Wpedantic -Iinclude
  -Iexamples/showcase -Ithird_party/stb examples/showcase/*.cpp
  examples/showcase/pages/*.cpp`.
- Next: watch the Build run for this commit — the first CI compile of the
  showcase against the real dependency stack on all three platforms and
  the first `capture.sh` run. Fix what it finds; then milestone I: the
  differential comparison against the reference-captures artifact (run
  `reference.yml` once for the baseline; compare all pages, accounting
  for the three identity-only strings), the benchmark comparison and the
  full-stack package. The Dawn dependency cache is keyed on
  `cmake/dependencies.cmake` and will be written by the first successful
  dependencies job; later runs reuse it. macOS runner jobs were cancelled
  twice by runner flakes (empty runner name); re-run failed jobs once a
  run completes.
