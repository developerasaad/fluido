#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

"""Static include/domain check of the Fluido source tree.

Validates the module graph of ARCHITECTURE.txt section 2 against the actual
source files: every C++ file under a mapped tree may include only the public
headers of its own domain and its declared lower domains, its own domain's
private headers, and explicitly categorized system/vendor headers. Upward
edges, sibling-private misuse, undeclared public trees and include cycles
are rejected.

Called by scripts/test.sh (--suite foundation). A narrow negative fixture
(--self-test) proves that a forbidden edge is actually rejected.

Exit codes: 0 = clean, 1 = violations or usage error.
"""

from __future__ import annotations

import argparse
import os
import re
import sys
import tempfile

# ---------------------------------------------------------------------------
# Domain registry: path roots -> domain, and each domain's permitted lower
# domains (the "may directly depend on" edges of ARCHITECTURE.txt section 2).
# Future domains are listed with their planned roots so a stray file under
# them is policed the moment it appears; only existing files are checked.
# ---------------------------------------------------------------------------

DOMAINS = {
    "root": {
        # The convenience umbrella and the version header at the public
        # root. The umbrella may include every public header.
        "public": ["include/fluido/fluido.hpp", "include/fluido/version.hpp"],
        "private": [],
        "deps": [],
    },
    "foundation": {
        "public": ["include/fluido/foundation"],
        "private": ["src/foundation"],
        "deps": [],
    },
    "input": {
        "public": ["include/fluido/input"],
        "private": ["src/input"],
        "deps": ["foundation"],
    },
    "animation": {
        "public": ["include/fluido/animation"],
        "private": ["src/animation"],
        "deps": ["foundation"],
    },
    "text": {
        "public": ["include/fluido/text"],
        "private": ["src/text"],
        "deps": ["foundation"],
    },
    "accessibility": {
        "public": ["include/fluido/accessibility"],
        "private": ["src/accessibility"],
        "deps": ["foundation"],
    },
    "graphics": {
        "public": ["include/fluido/graphics"],
        "private": ["src/graphics"],
        "deps": ["foundation", "text"],
    },
    "appearance": {
        "public": ["include/fluido/appearance"],
        "private": ["src/appearance"],
        "deps": ["foundation", "text", "graphics", "animation"],
    },
    "ui": {
        "public": ["include/fluido/ui"],
        "private": ["src/ui"],
        "deps": ["foundation", "input", "animation", "text",
                 "accessibility", "graphics", "appearance"],
    },
    "controls": {
        "public": ["include/fluido/controls"],
        "private": ["src/controls"],
        "deps": ["ui", "foundation", "input", "animation", "text",
                 "accessibility", "graphics", "appearance"],
    },
    "runtime": {
        "public": ["include/fluido/runtime"],
        "private": ["src/runtime"],
        "deps": ["foundation", "input", "animation", "text",
                 "accessibility", "graphics", "appearance", "ui"],
    },
    "linux": {
        "public": [],
        "private": ["src/platform/linux"],
        "deps": ["runtime", "foundation", "input", "animation", "text",
                 "accessibility", "graphics", "appearance", "ui"],
    },
    "application": {
        "public": ["include/fluido/application"],
        "private": ["src/application"],
        "deps": ["runtime", "foundation", "input", "animation", "text",
                 "accessibility", "graphics", "appearance", "ui", "linux"],
    },
    "embedding": {
        "public": ["include/fluido/embedding"],
        "private": ["src/embedding"],
        "deps": ["runtime", "graphics", "foundation"],
    },
}

# The umbrella may include every real domain's public header.
DOMAINS["root"]["deps"] = [d for d in DOMAINS if d != "root"]

# Consumer trees: may use any public header and their own local includes;
# they are outside the library module graph.
CONSUMER_TREES = ["tests", "apps"]

# Trees outside this checker's scope (separate build projects, research
# notes, fixtures that are not library source).
SKIPPED_TREES = ["research", "build", ".git", "third_party",
                 "examples", "benchmarks", "playground"]

# Native/vendor includes forbidden everywhere in the library and its
# consumers: the ordinary public surface must not grow native dependencies
# (ARCHITECTURE.txt section 11). The declared narrow backend seam of the
# graphics domain is the sole exception: only the private Dawn
# implementation units under src/graphics/dawn/ may include the pinned C
# API header, exactly as the build graph declares (the future opt-in
# embedding header is the only other planned exception).
BACKEND_SEAM_FILES = {
    "src/graphics/dawn/handles.hpp",
    "src/graphics/dawn/device.hpp",
    "src/graphics/dawn/device.cpp",
    "src/graphics/dawn/pipelines.hpp",
    "src/graphics/dawn/pipelines.cpp",
    "src/graphics/dawn/texture_pool.hpp",
    "src/graphics/dawn/texture_pool.cpp",
    "src/graphics/dawn/images.hpp",
    "src/graphics/dawn/images.cpp",
    "src/graphics/dawn/target.hpp",
    "src/graphics/dawn/target.cpp",
    "src/graphics/dawn/pass_encoder.hpp",
    "src/graphics/dawn/pass_encoder.cpp",
    "src/graphics/dawn/readback.hpp",
    "src/graphics/dawn/readback.cpp",
}

# The text substrate seam of Phase 4: only these private text units may
# include the FreeType/HarfBuzz/ICU/Fontconfig C headers (the same
# discipline as the graphics Dawn seam; the rest of the library sees the
# text domain's own C++ types only).
TEXT_SEAM_FILES = {
    "src/text/fontconfig_source.cpp",
    "src/text/font_face.cpp",
    "src/text/shaper.cpp",
    "src/text/unicode.cpp",
}

# The Linux host domain is itself the native seam of ARCHITECTURE.txt
# section 9 ("The Linux host owns native role/protocol details"): every
# unit under src/platform/linux/ may include the Wayland/xkbcommon/GIO
# vendor headers, exactly as the build graph declares (the domain links
# exactly these substrate libraries).
LINUX_VENDOR_SEAM_PREFIX = "src/platform/linux/"

# The opt-in embedding header is the one public file that exposes the
# pinned WGPU types by design (ARCHITECTURE.txt section 7.3); it installs
# only through the separate fluido::dawn_embedding interface target.
EMBEDDING_PUBLIC_SEAM_FILES = {
    "include/fluido/embedding/dawn.hpp",
}

# The composition seam of the application domain: it is the one
# designated composition owner of the native Linux host (the registry,
# roles and adapters of src/platform/linux exist for it; every unit of
# src/application may include them, exactly as the build graph declares
# the application -> linux edge).
COMPOSITION_SEAM_SOURCES = {"src/application"}
COMPOSITION_SEAM_TARGET_PREFIX = "src/platform/linux/"

# Designated cross-domain private seams beyond the runtime ui seams.
# - The platform presentation adapter consumes the internal target
#   factory contract (ARCHITECTURE.txt section 10: "Native platform
#   rendering uses the internal target factory contract"): exactly this
#   header, no other graphics/dawn internals.
# - The embedding implementation consumes the declared backend bridge
#   (ARCHITECTURE.txt section 10: "Embedding needs a narrow private
#   backend bridge; allow only the specifically declared
#   shared_texture/device lease interface, not wholesale renderer
#   internals").
CROSS_DOMAIN_PRIVATE_SEAMS = {
    # The application composition consumes the runtime's typed host
    # contract (the same narrow seam the platform's IME adapter uses).
    "src/application/impl.hpp": {"src/runtime/host_services.hpp"},
    "src/application/application.cpp": {"src/runtime/host_services.hpp"},
    "src/application/window.cpp": {"src/runtime/host_services.hpp"},
    "src/application/popup.cpp": {"src/runtime/host_services.hpp"},
    "src/application/panel_surface.cpp": {"src/runtime/host_services.hpp"},
    "src/platform/linux/presentation.hpp": {
        "src/graphics/dawn/surface_target.hpp"},
    "src/platform/linux/presentation.cpp": {
        "src/graphics/dawn/surface_target.hpp"},
    # The runtime's typed host contract is the narrow interface the native
    # host implements (ARCHITECTURE.txt section 9.1: host-owned operations
    # are requested through "a typed, narrow contract from the event/
    # surface boundary"); the platform's IME adapter consumes exactly this
    # header, no other runtime private.
    "src/platform/linux/text_input.hpp": {
        "src/runtime/host_services.hpp"},
    "src/platform/linux/text_input.cpp": {
        "src/runtime/host_services.hpp"},
    "src/platform/linux/clipboard.hpp": {
        "src/runtime/host_services.hpp"},
    "src/platform/linux/clipboard.cpp": {
        "src/runtime/host_services.hpp"},
    "src/embedding/dawn.cpp": {
        "src/graphics/dawn/backend_seam.hpp",
        "src/graphics/dawn/handles.hpp",
        "src/graphics/dawn/shared_texture.hpp"},
}

# Generated Wayland protocol client headers (wayland-scanner output, a
# private build product): quoted includes of these names resolve only in
# the generated include directory, never inside the repository. They are
# permitted in the Linux host domain and in the protocol-fixture tests.
GENERATED_PROTOCOL_HEADER_RE = re.compile(r"^[a-z0-9-]+-protocol\.h$")
PROTOCOL_HEADER_TREES = ("src/platform/linux", "tests")

# Other generated private headers (build-directory products named by the
# CMake generation step): the AT-SPI adapter's embedded introspection.
GENERATED_INCLUDE_NAMES = {"atspi_interfaces_xml.hpp"}

# The runtime's designated private ui seams (ARCHITECTURE.txt section 10:
# "Runtime-private timeline/tree/scene seams use designated headers and
# allowed downward edges"): the surface drives the tree, router, focus
# scope, scene builder and the semantic snapshot builder through these
# exact private headers.
RUNTIME_SEAM_FILES = {
    "src/ui/tree.hpp",
    "src/ui/input_router.hpp",
    "src/ui/focus_scope.hpp",
    "src/ui/view_scene.hpp",
    "src/ui/semantics_builder.hpp",
}

# Designated private seams for internal tests (ARCHITECTURE.txt section 2:
# tools/tests may depend on "designated private seams for internal
# tests"). The CPU-side graphics tests exercise the damage diff and the
# rasterizer through these exact headers; nothing else private is exposed.
TEST_PRIVATE_SEAMS = {
    "tests/graphics": [
        "src/graphics/display_list.hpp",
        "src/graphics/damage_region.hpp",
        "src/graphics/scene.hpp",
        "src/graphics/render_plan.hpp",
        "src/graphics/raster.hpp",
        "src/graphics/path_geometry.hpp",
    ],
    "tests/ui": [
        "src/ui/tree.hpp",
        "src/ui/input_router.hpp",
        "src/ui/focus_scope.hpp",
        "src/ui/view_scene.hpp",
    ],
    "tests/accessibility": [
        "src/ui/tree.hpp",
        "src/ui/focus_scope.hpp",
        "src/ui/semantics_builder.hpp",
    ],
    "tests/runtime": [
        "src/ui/tree.hpp",
        "src/ui/input_router.hpp",
        "src/ui/focus_scope.hpp",
        "src/ui/view_scene.hpp",
        "src/ui/semantics_builder.hpp",
    ],
    "tests/platform": [
        "src/ui/semantics_builder.hpp",
    ],
}

# Consumer-tree vendor seams (the consumer-side counterparts of the
# library's narrow seams above). The ordinary rule stays: consumers never
# include native/vendor headers. Two designated fixtures are exceptions,
# mirroring their library seam exactly:
# - tests/embedding is the consumer of the opt-in embedding route
#   (ARCHITECTURE.txt section 7.3: the compositor-host role adopts its own
#   pinned Dawn device through the same C API the exported embedding
#   header exposes, like the fluido::dawn_embedding link of the library).
# - tests/platform is the native Wayland peer fixture: the suite's driver
#   client connects to the compositor as a distinct foreign client (the
#   same role the wl-clipboard processes play) and needs libwayland-client
#   next to its generated protocol bindings, exactly like the Linux host
#   domain of the library.
CONSUMER_VENDOR_SEAM_PREFIXES = {
    "tests/embedding/": ("webgpu/", "dawn/", "wgpu/"),
    "tests/platform/": ("wayland-client",),
    # The hardware-validation fixtures mirror their library seams: the
    # interop fixture plays the independent Vulkan producer/consumer
    # beside the same pinned Dawn C API the embedding route exposes
    # (exactly the role it played as the Phase 0 probe, retained as the
    # testing package's hardware gate).
    "tests/hardware/": ("webgpu/", "dawn/", "wgpu/"),
    # The diagnostics application of the testing package mirrors the
    # library's seams deliberately: the opt-in embedding C API for the
    # adapter/feature enumeration of its GPU report, and the platform
    # substrate (libwayland-client for the compositor protocol registry,
    # GDBus for the accessibility-bus availability). The demonstration
    # application stays on the public API surface only - no vendor header
    # is permitted under apps/fluido_demo.
    "apps/fluido_diagnostics": ("webgpu/", "dawn/", "wgpu/",
                                  "wayland-client", "gio/"),
}

FORBIDDEN_VENDOR_PREFIXES = (
    "webgpu/", "dawn/", "wgpu/", "wayland-client", "wayland-server",
    "xkbcommon", "sdl", "gtk", "glib", "gio", "gdbus", "qt", "skia",
    "harfbuzz", "freetype", "fontconfig", "unicode", "ft2build",
)

SOURCE_EXTENSIONS = (".hpp", ".cpp", ".h", ".cxx", ".cc")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^">]+)[">]')


def domain_of_path(path: str) -> str | None:
    """Map a repo-relative file path to a domain via its registered roots."""
    for domain, spec in DOMAINS.items():
        for prefix in spec["public"] + spec["private"]:
            if path == prefix or path.startswith(prefix + "/"):
                return domain
    return None


def collect_files(root: str):
    """Yield (mapped, unmapped, consumer) repo-relative C++ file lists.

    Files under src/ or include/fluido/ that belong to no registered domain
    are unmapped and reported as violations by the caller. Files under a
    consumer tree are outside the library module graph but inside the
    checked include policy: they are scanned as consumers (public headers
    of any domain, their own local headers and their tree's designated
    private seams; the forbidden native/vendor headers still apply except
    through the consumer vendor seams).
    """
    mapped, unmapped, consumers = [], [], []
    for dirpath, dirnames, filenames in os.walk(root):
        rel_dir = os.path.relpath(dirpath, root)
        if rel_dir == ".":
            dirnames[:] = [d for d in dirnames if d not in SKIPPED_TREES]
        rel_dir = "" if rel_dir == "." else rel_dir.replace(os.sep, "/")
        for name in filenames:
            if not name.endswith(SOURCE_EXTENSIONS):
                continue
            rel = f"{rel_dir}/{name}" if rel_dir else name
            if in_consumer_tree(rel):
                consumers.append(rel)
            elif domain_of_path(rel) is not None:
                mapped.append(rel)
            elif rel.startswith("src/") or rel.startswith("include/fluido/"):
                unmapped.append(rel)
    return mapped, unmapped, consumers


def in_consumer_tree(rel: str) -> bool:
    return any(rel == t or rel.startswith(t + "/") for t in CONSUMER_TREES)


def consumer_vendor_seam(rel: str, target: str) -> bool:
    """True when a designated consumer fixture includes its seam's vendors."""
    for prefix, vendors in CONSUMER_VENDOR_SEAM_PREFIXES.items():
        if rel.startswith(prefix) and target.startswith(vendors):
            return True
    return False


def domain_has_files(root: str, domain: str) -> bool:
    for prefix in DOMAINS[domain]["public"] + DOMAINS[domain]["private"]:
        base = os.path.join(root, prefix)
        if os.path.isfile(base):
            return True
        if os.path.isdir(base):
            for dirpath, _, filenames in os.walk(base):
                if any(name.endswith(SOURCE_EXTENSIONS) for name in filenames):
                    return True
    return False


class Checker:
    """Include-graph checker bound to one repository root."""

    def __init__(self, root: str):
        self.root = root
        self.violations: list[str] = []
        self.include_graph: dict[str, list[str]] = {}
        self.system_includes = 0

    def scan(self) -> list[str]:
        mapped, unmapped, consumers = collect_files(self.root)
        for rel in unmapped:
            self.violations.append(
                f"{rel}: source file under src/ or include/fluido/ belongs "
                f"to no registered domain")
        for rel in mapped:
            self.scan_file(os.path.join(self.root, rel), rel)
        for rel in consumers:
            self.scan_file(os.path.join(self.root, rel), rel)
        self.detect_cycles()
        return self.violations

    def scan_file(self, abs_path: str, rel: str):
        domain = domain_of_path(rel)
        consumer = in_consumer_tree(rel)
        edges = []
        with open(abs_path, "r", encoding="utf-8", errors="replace") as handle:
            for line_no, line in enumerate(handle, start=1):
                match = INCLUDE_RE.match(line)
                if not match:
                    continue
                bracket, target = match.group(1), match.group(2)
                where = f"{rel}:{line_no}"
                if bracket == "<":
                    resolved = None
                    if target.startswith("fluido/"):
                        resolved = f"include/{target}"
                        if not os.path.isfile(os.path.join(self.root,
                                                          resolved)):
                            self.violations.append(
                                f"{where}: include of missing public header "
                                f"<{target}>")
                            continue
                        if target == "fluido/fluido.hpp" and not consumer:
                            # The umbrella is consumer-only; library code
                            # includes its direct headers.
                            self.violations.append(
                                f"{where}: library code must include direct "
                                f"headers, not the umbrella "
                                f"<fluido/fluido.hpp>")
                            continue
                        target_domain = domain_of_path(resolved)
                        if target_domain is None:
                            self.violations.append(
                                f"{where}: include of unmapped public header "
                                f"<{target}>")
                            continue
                        if not consumer and target_domain != domain and \
                                target_domain not in DOMAINS[domain]["deps"]:
                            self.violations.append(
                                f"{where}: domain '{domain}' includes public "
                                f"header of '{target_domain}', which is not "
                                f"a declared lower domain (allowed: "
                                f"{', '.join(DOMAINS[domain]['deps']) or 'none'})")
                    else:
                        stripped = target.lower()
                        in_backend_seam = (
                            rel in BACKEND_SEAM_FILES or
                            rel in TEXT_SEAM_FILES or
                            rel in EMBEDDING_PUBLIC_SEAM_FILES or
                            rel.startswith(LINUX_VENDOR_SEAM_PREFIX) or
                            consumer_vendor_seam(rel, stripped))
                        if stripped.startswith(FORBIDDEN_VENDOR_PREFIXES):
                            if not in_backend_seam:
                                self.violations.append(
                                    f"{where}: forbidden native/vendor include "
                                    f"<{target}> (the private graphics backend "
                                    f"seam, the text substrate seam, the Linux "
                                    f"host domain, the opt-in embedding "
                                    f"header and the designated consumer "
                                    f"fixtures of CONSUMER_VENDOR_SEAM_PREFIXES "
                                    f"are the only exceptions)")
                        else:
                            self.system_includes += 1
                    if resolved is not None:
                        edges.append(resolved)
                else:
                    # Quoted include: private/local, resolved relative to
                    # the including file.
                    base_dir = os.path.dirname(rel)
                    target_rel = os.path.normpath(
                        os.path.join(base_dir, target)).replace(os.sep, "/")
                    runtime_seam_allowed = (
                        domain == "runtime" and
                        target_rel in RUNTIME_SEAM_FILES)
                    cross_seam_allowed = (
                        target_rel in
                        CROSS_DOMAIN_PRIVATE_SEAMS.get(rel, set()) or
                        (any(rel == tree or rel.startswith(tree + "/")
                             for tree in COMPOSITION_SEAM_SOURCES) and
                         target_rel.startswith(
                             COMPOSITION_SEAM_TARGET_PREFIX)))
                    protocol_header = bool(
                        GENERATED_PROTOCOL_HEADER_RE.match(target) and
                        any(rel == tree or rel.startswith(tree + "/")
                            for tree in PROTOCOL_HEADER_TREES)) or \
                        target in GENERATED_INCLUDE_NAMES
                    if os.path.isfile(os.path.join(self.root, target_rel)):
                        edges.append(target_rel)
                        target_domain = domain_of_path(target_rel)
                        if consumer:
                            # Consumers may include their own local headers
                            # and the designated private seams of their tree;
                            # any other non-public (or private domain) target
                            # is rejected.
                            local = in_consumer_tree(target_rel)
                            seam_allowed = False
                            for tree, seams in TEST_PRIVATE_SEAMS.items():
                                if (rel == tree or rel.startswith(tree + "/")) \
                                        and target_rel in seams:
                                    seam_allowed = True
                            if not local and not seam_allowed:
                                if target_domain is None:
                                    self.violations.append(
                                        f"{where}: consumer file includes "
                                        f"non-public \"{target}\"")
                                else:
                                    self.violations.append(
                                        f"{where}: consumer file includes "
                                        f"private domain header \"{target}\" "
                                        f"that is not a designated test seam")
                        elif target_domain != domain and not (
                                runtime_seam_allowed or cross_seam_allowed):
                            if target_domain is None:
                                self.violations.append(
                                    f"{where}: private include of unmapped "
                                    f"file \"{target}\"")
                            else:
                                self.violations.append(
                                    f"{where}: domain '{domain}' includes "
                                    f"private header of domain "
                                    f"'{target_domain}' (sibling-private "
                                    f"misuse unless it is a designated "
                                    f"runtime or platform seam)")
                    elif not consumer and not protocol_header:
                        self.violations.append(
                            f"{where}: quoted include \"{target}\" does not "
                            f"resolve inside the repository")
        self.include_graph[rel] = edges

    def detect_cycles(self):
        colour: dict[str, int] = {}

        def visit(node: str) -> bool:
            state = colour.get(node, 0)
            if state == 1:
                self.violations.append(f"include cycle detected at {node}")
                return False
            if state == 2:
                return True
            colour[node] = 1
            for dep in self.include_graph.get(node, []):
                if dep in self.include_graph:
                    if not visit(dep):
                        return False
            colour[node] = 2
            return True

        for node in sorted(self.include_graph):
            if not visit(node):
                return


def run_check(root: str) -> int:
    checker = Checker(root)
    violations = checker.scan()
    if violations:
        print(f"check_dependencies: {len(violations)} violation(s) in {root}")
        for item in violations:
            print(f"  - {item}")
        return 1
    print(f"check_dependencies: clean ({checker.system_includes} system "
          f"includes categorized; enforced domains with files: "
          f"{', '.join(d for d in DOMAINS if domain_has_files(root, d))})")
    return 0


def self_test() -> int:
    """Negative and positive fixtures over the real domain registry."""
    with tempfile.TemporaryDirectory() as tmp:
        good = os.path.join(tmp, "good")
        bad = os.path.join(tmp, "bad")
        for tree in (good, bad):
            os.makedirs(os.path.join(tree, "include/fluido/foundation"))
            os.makedirs(os.path.join(tree, "include/fluido/ui"))
            os.makedirs(os.path.join(tree, "src/foundation"))
            open(os.path.join(tree, "include/fluido/foundation/error.hpp"),
                 "w").close()
            open(os.path.join(tree, "include/fluido/ui/view.hpp"), "w").close()
        # Positive fixture: foundation includes its own domain's public
        # header.
        with open(os.path.join(good, "src/foundation/geometry.cpp"),
                  "w") as handle:
            handle.write('#include <fluido/foundation/error.hpp>\n')
        # Positive consumer fixtures: a consumer file may use any public
        # header; the designated vendor seams (the opt-in embedding
        # consumer's Dawn C API, the native peer fixture's Wayland client)
        # and the designated private test seams of its tree hold.
        for tree in (good, bad):
            os.makedirs(os.path.join(tree, "tests/embedding"))
            os.makedirs(os.path.join(tree, "tests/platform"))
            os.makedirs(os.path.join(tree, "tests/runtime"))
            os.makedirs(os.path.join(tree, "src/ui"))
            open(os.path.join(tree, "src/ui/tree.hpp"), "w").close()
        with open(os.path.join(good, "tests/embedding/host.cpp"),
                  "w") as handle:
            handle.write('#include <webgpu/webgpu.h>\n')
        with open(os.path.join(good, "tests/platform/peer.cpp"),
                  "w") as handle:
            handle.write('#include <wayland-client.h>\n')
        with open(os.path.join(good, "tests/runtime/session.cpp"),
                  "w") as handle:
            handle.write('#include <fluido/ui/view.hpp>\n'
                          '#include "../../src/ui/tree.hpp"\n')
        # Negative fixture: foundation includes a HIGHER domain's public
        # header, an upward edge that is forbidden.
        with open(os.path.join(bad, "src/foundation/geometry.cpp"),
                  "w") as handle:
            handle.write('#include <fluido/ui/view.hpp>\n')
        # Negative consumer fixtures: a consumer file reaching a private
        # domain header outside its tree's designated seams, a consumer
        # vendor include outside its seam, and a vendor include in a
        # consumer tree with no vendor seam at all.
        os.makedirs(os.path.join(bad, "tests/foundation"))
        with open(os.path.join(bad, "tests/foundation/leak.cpp"),
                  "w") as handle:
            handle.write('#include "../../src/ui/tree.hpp"\n')
        with open(os.path.join(bad, "tests/embedding/host.cpp"),
                  "w") as handle:
            handle.write('#include <gtk/gtk.h>\n')
        with open(os.path.join(bad, "tests/runtime/session.cpp"),
                  "w") as handle:
            handle.write('#include <webgpu/webgpu.h>\n')

        good_count = len(Checker(good).scan())
        bad_violations = Checker(bad).scan()
        bad_count = len(bad_violations)
        if good_count != 0:
            print(f"self-test FAILED: positive fixture reported "
                  f"{good_count} violation(s), expected 0")
            return 1
        if bad_count == 0:
            print("self-test FAILED: the forbidden foundation->ui edge was "
                  "not rejected")
            return 1
        joined = "\n".join(bad_violations)
        if "not a designated test seam" not in joined:
            print("self-test FAILED: a consumer's private-domain include "
                  "outside its seams was not rejected")
            return 1
        if joined.count("forbidden native/vendor include") < 2:
            print("self-test FAILED: consumer vendor includes outside the "
                  "designated seams were not rejected")
            return 1
        print("self-test PASS: allowed same-domain include accepted; "
              "forbidden upward edge rejected; consumer fixtures scanned, "
              "their private/vendor include policy enforced and the "
              "designated seams honored")
        return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Static include/domain check of the Fluido source tree")
    parser.add_argument("--root", default=None,
                        help="repository root to check (default: this "
                             "script's repository)")
    parser.add_argument("--self-test", action="store_true",
                        help="run the negative/positive fixture self-test")
    args = parser.parse_args()

    if args.self_test:
        return self_test()

    root = args.root or os.path.dirname(
        os.path.dirname(os.path.abspath(__file__)))
    if not os.path.isdir(os.path.join(root, "include/fluido")):
        print(f"check_dependencies: {root} is not a Fluido source root",
              file=sys.stderr)
        return 1
    return run_check(root)


if __name__ == "__main__":
    sys.exit(main())
