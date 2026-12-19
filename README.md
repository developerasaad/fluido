# Fluido

Fluido is a native retained-mode UI framework and GPU rendering engine for
the Linux desktop, written in C++23 with Dawn Native on Vulkan and a
Wayland-first native host. It is designed for native applications,
desktop shells and compositor-embedded interfaces that use the same view,
layout, material, text, input and animation systems.

The framework is in active development on the `next` branch. The current
build implements the foundation domain: logical geometry (point, size,
rect, insets, pixel extent, scale), affine transforms with checked
inversion, linear-premultiplied color with explicit sRGB boundaries,
monotonic time values, generation-checked identity handles and the
`Result<T>` error contract. The graphics engine, text stack, view system,
native Wayland host and controls arrive in later implementation phases;
see `docs/ARCHITECTURE.txt`, `docs/DESIGN.txt` and `docs/IMPLEMENTATION.txt`
for the authoritative specifications.

## Build and test

The build targets Debian 13 (trixie) x86_64 with GCC (C++23), CMake 3.25+
and Ninja:

```sh
./scripts/dependencies.sh --install --suite foundation  # toolchain only
./scripts/build.sh --preset ci-release                  # library + tests
./scripts/test.sh --suite foundation --preset ci-release
```

The foundation suite runs the focused unit tests, the static
include/domain boundary check (with its negative fixture), the shared
library export contract and an installed-package consumer check. A
sanitizer configuration (`--preset ci-sanitize`) runs the same tests under
ASan/UBSan. The Phase 0 dependency and native-feasibility probe fixtures
under `probes/` build separately with `scripts/build.sh --project probes`
and validate the pinned Dawn/Vulkan stack and Wayland presentation; see
`docs/TASKS.txt` for their status.

## Status and limitations

The toolkit is not complete: only the foundation domain is implemented.
There is no renderer, text system, widget set, native window host or
package release yet, and nothing here claims any proprietary platform's
private implementation. The `main` branch preserves the historical
immediate-mode port unchanged; it is a study reference, not the product.

## Licensing

First-party Fluido material is licensed under the Fluido Software License
1.0 (`LICENSE.txt`); see `NOTICE` for the ownership map, third-party licenses
and the terms of retained historical material. The repository is
source-available; it is not open source under the OSI definition.
