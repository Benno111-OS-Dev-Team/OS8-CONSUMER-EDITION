#!/usr/bin/env python3
# PROJECT:     LiberNT boot media
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OS 8 Intel Mac boot picker artwork
# COPYRIGHT:   Copyright 2026 LiberNT
import os
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "media/boot/mac"
LOGO = ROOT / "media/graphics/branding/os8-logo.png"
FONT = os.environ.get("OS8_BRAND_FONT", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")


def magick(*args):
    return subprocess.check_output(["magick", *map(str, args)])


def chunk(tag, data):
    return struct.pack(">4sI", tag, len(data) + 8) + data


def icon(size, fmt):
    return magick(LOGO, "-trim", "+repage", "-resize", f"{size}x{size}",
                  "-background", "none", "-gravity", "center",
                  "-extent", f"{size}x{size}", "-strip", "-depth", 8, fmt)


def literal_rle(values):
    return b"".join(bytes([len(values[i:i+128])-1]) + values[i:i+128]
                    for i in range(0, len(values), 128))


def build_icon():
    parts = []
    for size, rgb_tag, alpha_tag in [(32, b"il32", b"l8mk"), (128, b"it32", b"t8mk")]:
        rgba = icon(size, "RGBA:-")
        assert len(rgba) == 4 * size * size
        rgb = b"".join(literal_rle(rgba[c::4]) for c in range(3))
        parts += [chunk(rgb_tag, (b"\0"*4 if size == 128 else b"") + rgb),
                  chunk(alpha_tag, rgba[3::4])]
    for size, tag in [(128, b"ic07"), (256, b"ic08")]:
        parts.append(chunk(tag, icon(size, "PNG32:-")))
    return chunk(b"icns", b"".join(parts))


def build_label(scale):
    width, height = 48 * scale, 12 * scale
    gray = magick("-size", f"{width}x{height}", "xc:white", "-font", FONT,
                  "-pointsize", 11 * scale, "-fill", "black", "-gravity", "center",
                  "-annotate", "+0+0", "OS 8", "-depth", 8, "GRAY:-")
    assert len(gray) == width * height
    palette = bytes.fromhex("00 f6 f7 2a f8 f9 55 fa fb 80 fc fd ab fe ff d6")
    pixels = bytes(palette[(255 - value + 8) // 17] for value in gray)
    return struct.pack(">BHH", 1, width, height) + pixels


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "VolumeIcon.icns").write_bytes(build_icon())
    (OUT / "disk_label").write_bytes(build_label(1))
    (OUT / "disk_label_2x").write_bytes(build_label(2))
    (OUT / "disk_label.contentDetails").write_bytes(b"OS 8")
