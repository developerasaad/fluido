Fluido testing package (Linux x86-64, Debian 13 compatible)
===========================================================

This package contains the compiled Fluido UI framework together with the
runnable test suite, the native demonstration application and the
hardware diagnostics tool. Extract the archive and execute run.sh: no
build, no development tools and no root privileges are required. The
package uses the system's own Vulkan driver and Wayland environment; it
bundles no drivers and replaces no system libraries.

Contents
--------
bin/fluido-demo          The native demonstration application (two
                         windows, glass materials, editing, a popup and
                         spring motion). Run it inside a Wayland session.
bin/fluido-diagnostics  The hardware and environment report: GPU
                         adapter, Vulkan capabilities, frame
                         measurements, Wayland protocols, the
                         accessibility bus and the external-texture
                         interoperability capability.
lib/                     libfluido.so and its versioned links (resolved
                         relative to the package at run time).
tests/                   The runnable test executables of the framework
                         and the independent DMA-BUF interop fixture.
assets/snapshots/        The reference snapshot gallery of this build
                         (offscreen, compositor-integrated and embedding
                         categories; see the manifest inside).
LICENSE/, LICENSE.txt, NOTICE
                         The license and attribution payload of this
                         distribution.
BUILD.txt                The exact source commit, toolchain and build
                         configuration of this package.

Quick start
-----------
    ./run.sh

run.sh verifies the runtime prerequisites (reporting anything missing
with the Debian package that provides it), runs the CPU, text and GPU
test groups and regenerates the offscreen snapshot gallery on this
machine. The independent DMA-BUF interop fixture reports PROVEN on
adapters with external-memory support and PENDING HARDWARE VALIDATION
otherwise (it is the hardware gate of the external compositor texture
route, deliberately not claimed from capability enumeration alone).

The demonstration application and the compositor-integrated fixtures
need a live Wayland session:

    ./bin/fluido-demo
    ./bin/fluido-diagnostics

tests/native_wayland_tests and tests/fluido_atspi_provider drive the
compositor's virtual input devices, reconfigure the output scale and
use an isolated D-Bus accessibility session. Run them only inside a
disposable compositor session (for example labwc started on another
virtual terminal), never against your normal desktop session:

    WLR_BACKENDS=headless labwc &
    WAYLAND_DISPLAY=<socket> ./tests/native_wayland_tests

Requirements
------------
Debian 13 (trixie) x86-64 or a compatible distribution with:
  - glibc and the ordinary runtime libraries (libwayland-client0,
    libxkbcommon0, libglib2.0-0t64, libicu76, libharfbuzz0b,
    libfreetype6, libfontconfig1)
  - a Vulkan loader and driver (mesa-vulkan-drivers provides the
    lavapipe software adapter; a physical GPU is better)
  - a Wayland compositor for the demonstration and the native fixtures
  - fonts (fonts-dejavu-core) for the text test group

This package is validated on Debian 13; no universal Linux portability
is claimed.

Licensing
---------
First-party Fluido material is licensed under the Fluido Software
License 1.0 (LICENSE.txt); LICENSE/ carries the applicable third-party
license texts and NOTICE the ownership map. The library links the
pinned Dawn Native build statically (its license ships in LICENSE/).
See LICENSE.txt for the exact grant.
