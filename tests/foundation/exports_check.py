#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

"""Shared-library export contract check (IMPLEMENTATION.txt 7.3).

Verifies on the built libfluido.so that:
  - the expected FLUIDO_API functions are dynamically exported (strong
    defined symbols), and no unexpected strong fluido:: symbol is exported
    (private symbols must stay hidden);
  - the library carries the versioned SONAME libfluido.so.<major>.

Exit codes: 0 = contract satisfied, 1 = violations or usage error.
"""

from __future__ import annotations

import subprocess
import sys

# Demangled signatures of the exported surface (matched by prefix).
EXPECTED_EXPORTS = (
    "fluido::to_pixel_size(",
    "fluido::to_logical_size(",
    "fluido::Transform::rotation(",
    "fluido::Transform::inverted(",
    "fluido::Color::from_srgb8(",
    "fluido::Color::from_srgb8_premultiplied(",
    "fluido::Color::to_srgb8(",
)


def run(command: list[str]) -> str:
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"{' '.join(command)} failed: {result.stderr}")
    return result.stdout


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: exports_check.py <libfluido.so path>", file=sys.stderr)
        return 1
    library = sys.argv[1]

    # Defined dynamic symbols, demangled.
    listing = run(["nm", "-D", "-C", "--defined-only", library])
    strong: list[str] = []
    weak: list[str] = []
    for line in listing.splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        symbol_type, name = parts[1], parts[2]
        if symbol_type in ("T", "t", "D", "d", "B", "b"):
            strong.append(name)
        elif symbol_type in ("W", "w", "V", "v"):
            weak.append(name)

    unexpected = [
        name for name in strong
        if name.startswith("fluido::")
        and not any(name.startswith(prefix) for prefix in EXPECTED_EXPORTS)
    ]
    missing = [
        prefix for prefix in EXPECTED_EXPORTS
        if not any(name.startswith(prefix) for name in strong)
    ]

    violations = []
    if missing:
        violations.append(f"missing exported functions: {missing}")
    if unexpected:
        violations.append(
            f"unexpected strong fluido:: exports (private symbols must be "
            f"hidden): {unexpected}")

    # Versioned SONAME.
    dynamic = run(["readelf", "-d", library])
    soname = None
    for line in dynamic.splitlines():
        stripped = line.strip()
        if "(SONAME)" in stripped:
            soname = stripped.split("Library soname:")[-1].strip("[] ")
            break
    if soname != "libfluido.so.0":
        violations.append(f"SONAME is {soname!r}, expected 'libfluido.so.0'")

    if violations:
        print(f"exports_check: {len(violations)} violation(s) on {library}")
        for item in violations:
            print(f"  - {item}")
        return 1

    print(f"exports_check: {len(EXPECTED_EXPORTS)} exported function(s), "
          f"SONAME {soname}, {len(weak)} weak inline symbol(s) (contract "
          f"satisfied)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
