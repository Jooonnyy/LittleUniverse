#!/usr/bin/env python3
"""Convert a mascot cut-out (subject on pure black) to mascot_bitmap.h.

Usage:
    python make_mascot_bitmap.py <source-image> [output-header]

The subject is auto-cropped by its non-black bounding box, resized to
100x128, converted to RGB565, and emitted with a 1-bit transparency
mask (black pixels transparent) for the prism display.

Requires: Pillow, numpy.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageEnhance

W, H = 100, 128


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    src = Path(sys.argv[1])
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("mascot_bitmap.h")

    im = Image.open(src).convert("RGB")
    a = np.asarray(im).astype(int)
    mask = a.sum(axis=2) > 60
    ys, xs = np.where(mask)
    pad = 8
    box = (
        max(0, xs.min() - pad),
        max(0, ys.min() - pad),
        min(im.width, xs.max() + pad + 1),
        min(im.height, ys.max() + pad + 1),
    )
    im = im.crop(box).resize((W, H), Image.LANCZOS)
    im = ImageEnhance.Color(im).enhance(1.05)
    im = ImageEnhance.Sharpness(im).enhance(1.2)

    a = np.asarray(im).astype(int)
    mask = a.sum(axis=2) > 30

    lines = [
        "#pragma once",
        "",
        "#include <Arduino.h>",
        "",
        "// Mascot bitmap: user-provided cut-out on pure black background,",
        "// converted to RGB565 with a 1-bit transparency mask.",
        "// Black pixels are skipped when drawing, so stars and orbit",
        "// particles show through on the prism.",
        "// Regenerate with tools/make_mascot_bitmap.py.",
        f"#define MASCOT_W {W}",
        f"#define MASCOT_H {H}",
        "",
        "static const uint16_t mascotBitmap[MASCOT_W * MASCOT_H] PROGMEM = {",
    ]
    vals = [rgb565(int(r), int(g), int(b)) for r, g, b in a.reshape(-1, 3)]
    for i in range(0, len(vals), 12):
        lines.append("    " + ", ".join(f"0x{v:04X}" for v in vals[i:i + 12]) + ",")
    lines += [
        "};",
        "",
        "// 1 bit per pixel, MSB first, row-major. 1 = draw, 0 = transparent.",
        "static const uint8_t mascotMask[(MASCOT_W * MASCOT_H + 7) / 8] PROGMEM = {",
    ]
    bits = mask.reshape(-1)
    bytes_out = []
    for i in range(0, len(bits), 8):
        byte = 0
        for j, bit in enumerate(bits[i:i + 8]):
            if bit:
                byte |= 1 << (7 - j)
        bytes_out.append(byte)
    for i in range(0, len(bytes_out), 16):
        lines.append("    " + ", ".join(f"0x{v:02X}" for v in bytes_out[i:i + 16]) + ",")
    lines.append("};")

    out.write_text("\n".join(lines) + "\n")
    print(f"wrote {out}: {W}x{H}, {int(mask.sum())} opaque px")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
