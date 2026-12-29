#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OS 8 Intel Mac boot picker resource format and FAT round trip
# COPYRIGHT:   Copyright 2026 LiberNT

from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
ASSETS = ROOT / "media/boot/mac"
PALETTE = set(bytes.fromhex("00 f6 f7 2a f8 f9 55 fa fb 80 fc fd ab fe ff d6"))


def check_assets():
    icon = (ASSETS / "VolumeIcon.icns").read_bytes()
    assert struct.unpack_from(">4sI", icon) == (b"icns", len(icon))
    offset, entries = 8, {}
    while offset < len(icon):
        tag, size = struct.unpack_from(">4sI", icon, offset)
        assert size >= 8 and offset + size <= len(icon) and tag not in entries
        entries[tag] = icon[offset+8:offset+size]
        offset += size
    assert offset == len(icon)
    for tag, size in [(b"ic07", 128), (b"ic08", 256)]:
        png = entries[tag]
        assert png[:8] == b"\x89PNG\r\n\x1a\n"
        assert struct.unpack_from(">II", png, 16) == (size, size)
        assert png[25] == 6
    for rgb_tag, alpha_tag, size in [(b"il32", b"l8mk", 32), (b"it32", b"t8mk", 128)]:
        assert len(entries[alpha_tag]) == size * size
        assert min(entries[alpha_tag]) == 0 and max(entries[alpha_tag]) == 255
        data = entries[rgb_tag]
        cursor = 4 if size == 128 else 0
        assert cursor == 0 or data[:cursor] == bytes(cursor)
        for _ in range(3):
            count = 0
            while count < size * size:
                run = data[cursor]
                cursor += 1
                if run < 128:
                    count += run + 1
                    cursor += run + 1
                else:
                    count += run - 125
                    cursor += 1
            assert count == size * size
        assert cursor == len(data)

    for name, scale in [("disk_label", 1), ("disk_label_2x", 2)]:
        label = (ASSETS / name).read_bytes()
        assert struct.unpack_from(">BHH", label) == (1, 48*scale, 12*scale)
        assert len(label) == 5 + 48*12*scale*scale
        assert set(label[5:]) <= PALETTE
        assert 0 in label[5:] and 0xd6 in label[5:]
    assert (ASSETS / "disk_label.contentDetails").read_bytes() == b"OS 8"


def check_media(fatten):
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        for sectors, variant in [(16384, []), (131072, ["fat32"])]:
            image = work / f"{sectors}.fat"
            args = [fatten, str(image), "-format", str(sectors), *variant, "OS 8",
                    "-mkdir", "EFI", "-mkdir", "EFI/BOOT",
                    "-mkdir", "EFI/LiberNT", "-mkdir", "EFI/LiberNT/Boot"]
            pairs = [(ASSETS / "VolumeIcon.icns", ".VolumeIcon.icns")]
            for name in ("disk_label", "disk_label_2x", "disk_label.contentDetails"):
                for directory in ("EFI/BOOT", "EFI/LiberNT/Boot"):
                    pairs.append((ASSETS / name, f"{directory}/.{name}"))
            for source, dest in pairs:
                args += ["-add", str(source), dest]
            subprocess.run(args, check=True)
            with image.open("rb") as file:
                boot = file.read(512)
            label_offset = 71 if variant else 43
            assert boot[label_offset:label_offset+11] == b"OS 8       "
            for source, dest in pairs:
                output = work / "extracted"
                subprocess.run([fatten, str(image), "-extract", dest, str(output)], check=True)
                assert output.read_bytes() == source.read_bytes()


if __name__ == "__main__":
    check_assets()
    check_media(sys.argv[1])
    print("OS 8 icon, labels and FAT boot resource round trip: PASS")
