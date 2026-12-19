#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

"""Verifies the compositor captures produced by the wayland_present probe.

The probe presents a known opaque red window, a window whose right half
is a known premultiplied translucent blue, and a resized smaller red
window to a real compositor; grim captures the composited output. This
script checks that the three captures contain the expected content:
placement is compositor policy, so the assertions are region-count
based rather than absolute positions.
"""

import sys

from PIL import Image

MIN_SHARE = 0.02


def fractions(path):
    """Returns (red_fraction, blue_dominant_fraction) of the capture."""
    image = Image.open(path).convert("RGBA")
    width, height = image.size
    red = 0
    blue = 0
    pixels = image.getdata()
    for r, g, b, a in pixels:
        if r > 200 and g < 60 and b < 60 and a > 200:
            red += 1
        elif b > 100 and b > r + 40 and b > g + 40:
            blue += 1
    total = width * height
    return red / total, blue / total


def main(argv):
    if len(argv) != 4:
        print(f"usage: {argv[0]} capture-1 capture-2 capture-3", file=sys.stderr)
        return 2
    c1, c2, c3 = argv[1], argv[2], argv[3]
    failures = 0

    red1, blue1 = fractions(c1)
    print(f"capture-1: red={red1:.3f} blue-dominant={blue1:.3f}")
    if red1 < MIN_SHARE:
        print("FAIL  capture-1: opaque red window not visible in composited output")
        failures += 1
    else:
        print("PASS  capture-1: opaque window composited")

    red2, blue2 = fractions(c2)
    print(f"capture-2: red={red2:.3f} blue-dominant={blue2:.3f}")
    if red2 < MIN_SHARE:
        print("FAIL  capture-2: opaque half not visible")
        failures += 1
    else:
        print("PASS  capture-2: opaque half composited")
    if blue2 < MIN_SHARE:
        print("FAIL  capture-2: premultiplied translucent half not visible")
        failures += 1
    else:
        print("PASS  capture-2: premultiplied translucent half composited")

    red3, blue3 = fractions(c3)
    print(f"capture-3: red={red3:.3f} blue-dominant={blue3:.3f}")
    if red3 <= 0:
        print("FAIL  capture-3: resized window not visible")
        failures += 1
    elif red3 >= red1:
        print("FAIL  capture-3: resized window did not shrink in composited output")
        failures += 1
    else:
        print("PASS  capture-3: resized window composited smaller")

    print(f"verify_captures: {failures} failed check(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
