"""Host tests: all writes are to temporary files or in-memory byte streams."""

import contextlib
import hashlib
import io
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import os8_media as media


def boot_image(iso=False):
    data = bytearray(40 * 2048 if iso else 4096)
    data[510:512] = b"\x55\xaa"
    data[450] = 0xEE if iso else 7
    struct.pack_into("<II", data, 454, 1, len(data) // 512 - 1)
    if iso:
        data[32769:32774] = b"CD001"
    return bytes(data)


def usb_node(**changes):
    node = {"name": "/dev/sdz", "type": "disk", "rm": True, "ro": False, "tran": "usb",
            "maj:min": "65:144", "size": 2000000, "log-sec": 512,
            "serial": "test-serial", "model": "Test USB", "mountpoints": [None]}
    node.update(changes)
    return node


class MediaTests(unittest.TestCase):
    def inspect(self, data, extension):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work, "OS8" + extension)
            path.write_bytes(data)
            with path.open("rb") as stream:
                result = media.inspect_image(stream, path)
                self.assertEqual(stream.tell(), 0)
                return result

    def test_raw_image_and_hybrid_iso(self):
        for extension, data in [(".iso", boot_image(True)), (".img", boot_image())]:
            self.assertEqual(self.inspect(data, extension), (len(data), hashlib.sha256(data).hexdigest()))

    def test_reject_invalid_images(self):
        for data, extension in [(b"x" * 1024, ".img"), (boot_image() + b"x", ".img"),
                                (boot_image(), ".iso"), (boot_image(), ".zip"),
                                (boot_image()[:1024], ".img")]:
            with self.subTest(extension=extension, size=len(data)):
                with self.assertRaises(ValueError):
                    self.inspect(data, extension)
        nonhybrid = bytearray(boot_image(True))
        nonhybrid[450] = 0
        with self.assertRaises(ValueError):
            self.inspect(nonhybrid, ".iso")

    def test_exact_write_and_readback(self):
        data = boot_image(True)
        with tempfile.TemporaryDirectory() as work:
            path = Path(work, "target.bin")
            path.write_bytes(b"!" * (len(data) + 4096))
            with path.open("r+b", buffering=0) as target, contextlib.redirect_stdout(io.StringIO()):
                media.flash(io.BytesIO(data), target, len(data), hashlib.sha256(data).hexdigest(), lambda f: f.flush())
            self.assertEqual(path.read_bytes(), data + b"!" * 4096)

    def test_bad_readback(self):
        data = boot_image()
        target = io.BytesIO(b"\0" * len(data))

        def corrupt(f):
            f.seek(0)
            f.write(b"bad")

        with self.assertRaisesRegex(ValueError, "verification failed"), contextlib.redirect_stdout(io.StringIO()):
            media.flash(io.BytesIO(data), target, len(data), hashlib.sha256(data).hexdigest(), corrupt)

    def test_source_change(self):
        data = boot_image()
        with self.assertRaisesRegex(ValueError, "changed"), contextlib.redirect_stdout(io.StringIO()):
            media.flash(io.BytesIO(data), io.BytesIO(), len(data), "0" * 64, lambda f: None)

    def test_short_write_and_read_are_errors(self):
        class ShortWriter(io.BytesIO):
            def write(self, data):
                return 0

        with self.assertRaisesRegex(ValueError, "disk write"), contextlib.redirect_stdout(io.StringIO()):
            media.flash(io.BytesIO(b"x" * 512), ShortWriter(), 512, "0" * 64, lambda f: None)
        with self.assertRaisesRegex(ValueError, "Unexpected end"):
            media.digest(io.BytesIO(b"x"), 512)

    def test_disk_eligibility(self):
        candidates = [usb_node(), usb_node(name="/dev/sda", rm=False), usb_node(name="/dev/sdb", ro=True),
                      usb_node(name="/dev/sdc", tran="sata"), usb_node(name="/dev/sdd1", type="part"),
                      usb_node(name="/dev/sde", rm="0")]
        disks = media.linux_disks(candidates)
        self.assertEqual([d.path for d in disks], ["/dev/sdz"])
        self.assertRaises(ValueError, media.check_target, media.Disk("disk", 512, 512, "usb", "a"), 1024)
        self.assertRaises(ValueError, media.check_target, media.Disk("disk", 8192, 4096, "usb", "a"), 1024)

    def test_mounted_or_dependent_devices_rejected(self):
        disk = media.linux_disks([usb_node()])[0]
        for child in [{"name": "/dev/sdz1", "type": "part", "maj:min": "65:145", "mountpoints": ["/mnt/usb"]},
                      {"name": "/dev/dm-0", "type": "crypt", "maj:min": "253:0", "mountpoints": [None]}]:
            with self.subTest(child=child):
                with patch.object(media.Path, "is_dir", return_value=True), patch.object(media.Path, "iterdir", return_value=iter(())):
                    with self.assertRaises(ValueError):
                        media.linux_idle(disk, [usb_node(children=[child])])

    def test_main_dry_run_and_bad_hash_do_not_open_device(self):
        data = boot_image()
        disk = media.Disk("/dev/sdz", 2 * len(data), 512, "Test", "identity")
        with tempfile.TemporaryDirectory() as work, patch.object(media.sys, "platform", "linux"), \
             patch.object(media, "linux_disks", return_value=[disk]), patch.object(media, "open_linux") as open_disk, \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            path = Path(work, "OS8.img")
            path.write_bytes(data)
            self.assertEqual(media.main([str(path), "--target", disk.path, "--dry-run"]), 0)
            self.assertEqual(media.main([str(path), "--target", disk.path, "--sha256", "0" * 64]), 1)
            self.assertEqual(media.main([str(path), "--target", "/dev/sda", "--dry-run"]), 1)
            with patch("builtins.input", return_value="NO"):
                self.assertEqual(media.main([str(path), "--target", disk.path]), 1)
            open_disk.assert_not_called()

    def test_windows_descriptor_and_extents(self):
        # Exercise the byte-level parser without importing ctypes' Windows DLLs.
        win = object.__new__(media.Windows)
        desc = bytearray(100)
        desc[10] = 1
        struct.pack_into("<IIIII", desc, 12, 36, 44, 0, 52, 7)
        desc[36:43] = b"Vendor\0"
        desc[44:48] = b"USB\0"
        desc[52:59] = b"123456\0"
        geometry = bytearray(32)
        struct.pack_into("<IQ", geometry, 20, 512, 8192)
        extents = bytearray(56)
        struct.pack_into("<I", extents, 0, 2)
        struct.pack_into("<I", extents, 8, 3)
        struct.pack_into("<I", extents, 32, 4)
        responses = {win.GET_DEVICE_NUMBER: struct.pack("<III", 7, 3, 0),
                     win.QUERY_PROPERTY: bytes(desc), win.GET_LENGTH: struct.pack("<Q", 8192),
                     win.GET_GEOMETRY_EX: bytes(geometry), win.GET_EXTENTS: bytes(extents), win.IS_WRITABLE: b""}
        win.control = lambda handle, code, payload=b"", size=0: responses[code]
        disk = win.inspect(1, r"\\.\PhysicalDrive3")
        self.assertEqual(disk, media.Disk(r"\\.\PhysicalDrive3", 8192, 512, "Vendor USB", "3:123456:Vendor USB"))
        self.assertEqual(win.extents(1), {3, 4})
        desc[10] = 0
        responses[win.QUERY_PROPERTY] = bytes(desc)
        with self.assertRaisesRegex(ValueError, "removable"):
            win.inspect(1, r"\\.\PhysicalDrive3")
        responses[win.GET_EXTENTS] = b"\xff" * 32
        with self.assertRaisesRegex(ValueError, "Invalid volume mapping"):
            win.extents(1)

    def test_windows_protects_system_and_image_disks(self):
        import ctypes as c
        import sys
        from unittest.mock import Mock

        win = object.__new__(media.Windows)
        win.c = c
        def windows_dir(buffer, n):
            buffer.value = r"C:\Windows"
            return len(buffer.value)
        win.windows_directory = windows_dir
        win.open = Mock()
        disk = media.Disk(r"\\.\PhysicalDrive3", 8192, 512, "USB", "identity")
        for mapping, message in [([{3}], "running OS disk"), ([{0}, {3}], "Source image")]:
            win.path_disk_numbers = Mock(side_effect=mapping)
            with patch.dict(sys.modules, {"msvcrt": Mock()}):
                with self.assertRaisesRegex(ValueError, message):
                    with win.open_disk(disk, Path("OS8.img")):
                        self.fail("Protected device was opened for writing")
            win.open.assert_not_called()

    def test_python_runtime_catalog(self):
        import configparser
        parser = configparser.ConfigParser(allow_no_value=True, interpolation=None)
        parser.read(Path(__file__).resolve().parents[1] / "base/setup/libernt/oobeapps.inf", encoding="ascii")
        for architecture, section, suffix in [("amd64", "x64", "-amd64"), ("arm64", "arm64", "-arm64"), ("x86", "x86", "")]:
            entry = "Python." + section
            self.assertIn(entry.lower(), parser["Apps." + architecture])
            pkg = parser[entry]
            self.assertEqual(pkg["File"].strip('"'), "python-3.14.11" + suffix + ".exe")
            self.assertTrue(pkg["Url"].strip('"').startswith("https://www.python.org/ftp/python/3.14.11/"))
            self.assertRegex(pkg["Sha256"].strip('"'), r"^[0-9a-f]{64}$")
            self.assertIn("InstallAllUsers=1", pkg["Arguments"])
            self.assertIn("TargetDir=\"\"%16422%\\Python314", pkg["Arguments"])
            self.assertIn("PrependPath=1", pkg["Arguments"])
            self.assertEqual(pkg["Preselected"], "no")
        self.assertNotIn("python.x64", parser["Apps.riscv64"])


if __name__ == "__main__":
    unittest.main()
