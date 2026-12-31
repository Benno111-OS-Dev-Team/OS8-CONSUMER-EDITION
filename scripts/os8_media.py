#!/usr/bin/env python3
"""Write a hybrid OS Setup ISO or raw OS disk image to a removable USB disk."""

import argparse
import contextlib
import hashlib
import json
import os
import re
import stat
import struct
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

SECTOR = 512
CHUNK = 4 * 1024 * 1024


@dataclass(frozen=True)
class Disk:
    path: str
    size: int
    sector: int
    model: str
    identity: str


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(stream, size):
    result = hashlib.sha256()
    while size:
        data = stream.read(min(size, CHUNK))
        require(data, "Unexpected end of image or device")
        result.update(data)
        size -= len(data)
    return result.hexdigest()


def inspect_image(stream, path):
    st = os.fstat(stream.fileno())
    size = st.st_size
    require(stat.S_ISREG(st.st_mode), "Image must be a regular file")
    require(size >= 2 * SECTOR and size % SECTOR == 0, "Image is not sector aligned")
    require(path.suffix.lower() in (".img", ".iso"), "Extract a raw .img or hybrid .iso first")
    mbr = stream.read(SECTOR)
    require(mbr[510:512] == b"\x55\xaa", "Image lacks a disk boot signature")
    partitions = []
    for i in range(4):
        offset = 446 + i * 16
        if mbr[offset + 4]:
            first, count = struct.unpack_from("<II", mbr, offset + 8)
            require(first > 0 and count > 0 and first + count <= size // SECTOR,
                    "Image partition lies outside the image")
            partitions.append(first)
    require(partitions, "Image lacks a partition table; non-hybrid ISO is not USB boot media")
    if path.suffix.lower() == ".iso":
        stream.seek(16 * 2048 + 1)
        require(stream.read(5) == b"CD001", "Image does not contain an ISO9660 volume")
    stream.seek(0)
    checksum = digest(stream, size)
    stream.seek(0)
    return size, checksum


def flash(source, target, size, expected, flush):
    """The caller owns an exclusive disk handle. Never truncate the target."""
    remaining = size
    copied_hash = hashlib.sha256()
    while remaining:
        data = source.read(min(remaining, CHUNK))
        require(len(data) == min(remaining, CHUNK), "Source changed while reading")
        copied_hash.update(data)
        view = memoryview(data)
        while view:
            written = target.write(view)
            require(written and written <= len(view) and written % SECTOR == 0,
                    "Invalid or short unaligned disk write")
            view = view[written:]
        remaining -= len(data)
        print(f"\rWriting: {(size - remaining) * 100 // size}%", end="", flush=True)
    print()
    flush(target)
    require(copied_hash.hexdigest() == expected, "Source image changed while writing")
    target.seek(0)
    print("Reading back and verifying SHA-256…")
    require(digest(target, size) == expected, "USB verification failed; do not boot this drive")


def check_target(disk, size):
    require(disk.sector == SECTOR, "OS media requires a 512-byte logical sector USB disk")
    require(disk.size >= size, "The USB disk is smaller than the image")


def linux_nodes():
    output = subprocess.check_output([
        "lsblk", "--bytes", "--paths", "--json", "--output",
        "NAME,TYPE,SIZE,RO,RM,TRAN,MODEL,SERIAL,MOUNTPOINTS,MAJ:MIN,LOG-SEC"
    ], text=True)
    return json.loads(output)["blockdevices"]


def linux_disks(nodes=None):
    if nodes is None:
        nodes = linux_nodes()
    result = []
    for node in nodes:
        if (node.get("type") != "disk" or node.get("rm") not in (True, 1, "1")
                or node.get("ro") not in (False, 0, "0")
                or node.get("tran") != "usb"):
            continue
        path = node["name"]
        if not re.fullmatch(r"/dev/sd[a-z]+", path):
            continue
        device = node["maj:min"]
        sys_path = Path("/sys/dev/block", device).resolve()
        try:
            sequence = (sys_path / "diskseq").read_text().strip()
        except OSError:
            sequence = ""
        if not sequence and not node.get("serial"):
            continue
        identity = f"{device}:{sys_path}:{sequence}:{node.get('serial')}:{node.get('model')}"
        result.append(Disk(path, int(node["size"]), int(node["log-sec"]),
                           str(node.get("model") or "USB disk").strip(), identity))
    return result


def linux_idle(disk, nodes):
    node = next((entry for entry in nodes if entry["name"] == disk.path), None)
    require(node is not None, "USB disk disappeared")
    for entry in [node] + node.get("children", []):
        require(not any(entry.get("mountpoints") or []), "Unmount all USB partitions (including swap) first")
        require(entry is node or entry["type"] == "part", "USB disk is in use by another storage layer")
        if entry is not node:
            require(not entry.get("children"), "USB partition has dependent devices")
        holders = Path("/sys/dev/block", entry["maj:min"], "holders")
        require(holders.is_dir() and not any(holders.iterdir()), "USB disk has storage holders or disappeared")


@contextlib.contextmanager
def open_linux(disk, _source_path):
    nodes = linux_nodes()
    require(disk in linux_disks(nodes), "USB identity changed before opening")
    linux_idle(disk, nodes)
    flags = os.O_RDWR | os.O_EXCL | os.O_NOFOLLOW
    fd = os.open(disk.path, flags)
    with os.fdopen(fd, "r+b", buffering=0) as target:
        st = os.fstat(target.fileno())
        require(stat.S_ISBLK(st.st_mode), "Target is no longer a block device")
        require(disk.identity.startswith(f"{os.major(st.st_rdev)}:{os.minor(st.st_rdev)}:"),
                "Block device identity changed")
        nodes = linux_nodes()
        require(disk in linux_disks(nodes), "USB identity changed after exclusive open")
        linux_idle(disk, nodes)
        yield target


class Windows:
    # Windows SDK winioctl.h: CTL_CODE values and structures. All operations
    # use existing Win32 APIs, including on OS; missing functions fail closed.
    QUERY_PROPERTY = 0x2D1400
    GET_DEVICE_NUMBER = 0x2D1080
    GET_LENGTH = 0x7405C
    GET_GEOMETRY_EX = 0x700A0
    GET_EXTENTS = 0x560000
    LOCK_VOLUME = 0x90018
    DISMOUNT_VOLUME = 0x90020
    IS_WRITABLE = 0x70024
    RW = 0xC0000000
    INVALID_HANDLE = None

    def __init__(self):
        import ctypes as c
        from ctypes import wintypes as w
        self.c, self.w = c, w
        self.INVALID_HANDLE = c.c_void_p(-1).value
        lib = c.WinDLL("kernel32", use_last_error=True)

        def bind(name, result, *args):
            method = getattr(lib, name)
            method.restype = result
            method.argtypes = args
            return method

        self.create = bind("CreateFileW", w.HANDLE, w.LPCWSTR, w.DWORD, w.DWORD,
                           w.LPVOID, w.DWORD, w.DWORD, w.HANDLE)
        self.close = bind("CloseHandle", w.BOOL, w.HANDLE)
        self.ioctl = bind("DeviceIoControl", w.BOOL, w.HANDLE, w.DWORD, w.LPVOID,
                          w.DWORD, w.LPVOID, w.DWORD, c.POINTER(w.DWORD), w.LPVOID)
        self.query_names = bind("QueryDosDeviceW", w.DWORD, w.LPCWSTR, w.LPWSTR, w.DWORD)
        self.first_volume = bind("FindFirstVolumeW", w.HANDLE, w.LPWSTR, w.DWORD)
        self.next_volume = bind("FindNextVolumeW", w.BOOL, w.HANDLE, w.LPWSTR, w.DWORD)
        self.close_volume = bind("FindVolumeClose", w.BOOL, w.HANDLE)
        self.drive_type = bind("GetDriveTypeW", w.UINT, w.LPCWSTR)
        self.volume_path = bind("GetVolumePathNameW", w.BOOL, w.LPCWSTR, w.LPWSTR, w.DWORD)
        self.volume_name = bind("GetVolumeNameForVolumeMountPointW", w.BOOL, w.LPCWSTR, w.LPWSTR, w.DWORD)
        self.windows_directory = bind("GetWindowsDirectoryW", w.UINT, w.LPWSTR, w.UINT)

    def error(self):
        return self.c.WinError(self.c.get_last_error())

    def open(self, path, access=0, flags=0):
        handle = self.create(path, access, 3, None, 3, flags, None)
        if handle == self.INVALID_HANDLE or handle is None:
            raise self.error()
        return handle

    def control(self, handle, code, payload=b"", size=0):
        src = self.c.create_string_buffer(payload) if payload else None
        dst = self.c.create_string_buffer(size) if size else None
        count = self.w.DWORD()
        if not self.ioctl(handle, code, src, len(payload), dst, size, self.c.byref(count), None):
            raise self.error()
        return dst.raw[:count.value] if dst is not None else b""

    def inspect(self, handle, path):
        number = self.control(handle, self.GET_DEVICE_NUMBER, size=12)
        require(len(number) == 12, "Incomplete storage device identity")
        device_type, disk_number, partition = struct.unpack("<III", number)
        require(device_type == 7 and disk_number == int(path.rsplit("Drive", 1)[1])
                and partition in (0, 0xFFFFFFFF), "Not a whole physical disk")
        desc = self.control(handle, self.QUERY_PROPERTY, struct.pack("<III", 0, 0, 0), 4096)
        require(len(desc) >= 36, "Incomplete storage descriptor")
        require(desc[10] == 1 and struct.unpack_from("<I", desc, 28)[0] == 7,
                "Not removable USB storage")

        def field(offset):
            pos = struct.unpack_from("<I", desc, offset)[0]
            return desc[pos:].split(b"\0", 1)[0].decode("ascii", "replace").strip() if 36 <= pos < len(desc) else ""

        model = " ".join(filter(None, (field(12), field(16)))) or "USB disk"
        serial = field(24)
        require(serial, "USB disk has no stable serial number")
        length = self.control(handle, self.GET_LENGTH, size=8)
        geometry = self.control(handle, self.GET_GEOMETRY_EX, size=256)
        require(len(length) == 8 and len(geometry) >= 32, "Incomplete disk geometry")
        sector = struct.unpack_from("<I", geometry, 20)[0]
        size = struct.unpack("<Q", length)[0]
        self.control(handle, self.IS_WRITABLE)
        require(size > 0 and struct.unpack_from("<Q", geometry, 24)[0] == size, "Disk geometry changed")
        return Disk(path, size, sector, model, f"{disk_number}:{serial}:{model}")

    def disks(self):
        names = self.c.create_unicode_buffer(65536)
        length = self.query_names(None, names, len(names))
        if not length:
            raise self.error()
        result = []
        for name in names[:length].split("\0"):
            if not re.fullmatch(r"PhysicalDrive[0-9]+", name):
                continue
            path = "\\\\.\\" + name
            try:
                handle = self.open(path, 0x80000000)
                try:
                    result.append(self.inspect(handle, path))
                finally:
                    self.close(handle)
            except (OSError, ValueError):
                continue
        return result

    def extents(self, handle):
        data = self.control(handle, self.GET_EXTENTS, size=65536)
        require(len(data) >= 32, "Volume mapping is incomplete")
        count = struct.unpack_from("<I", data)[0]
        require(0 < count <= (len(data) - 8) // 24, "Invalid volume mapping")
        return {struct.unpack_from("<I", data, 8 + 24 * i)[0] for i in range(count)}

    def path_disk_numbers(self, path):
        root = self.c.create_unicode_buffer(32768)
        name = self.c.create_unicode_buffer(1024)
        if not self.volume_path(str(path), root, len(root)) or not self.volume_name(root.value, name, len(name)):
            raise self.error()
        handle = self.open(name.value.rstrip("\\"))
        try:
            return self.extents(handle)
        finally:
            self.close(handle)

    def volumes(self):
        name = self.c.create_unicode_buffer(1024)
        handle = self.first_volume(name, len(name))
        if handle == self.INVALID_HANDLE:
            raise self.error()
        try:
            while True:
                # Local fixed/removable volumes only; unknown volume types are
                # not silently excluded because they may be raw partitions.
                if self.drive_type(name.value) not in (4, 5, 6):
                    yield name.value.rstrip("\\")
                if not self.next_volume(handle, name, len(name)):
                    if self.c.get_last_error() != 18:  # ERROR_NO_MORE_FILES
                        raise self.error()
                    break
        finally:
            self.close_volume(handle)

    def target_volumes(self, number):
        result = set()
        for path in self.volumes():
            handle = self.open(path)
            try:
                disks = self.extents(handle)
                if number in disks:
                    require(disks == {number}, "USB belongs to a multi-disk volume")
                    result.add(path)
            finally:
                self.close(handle)
        return result

    @contextlib.contextmanager
    def open_disk(self, disk, source_path):
        import msvcrt
        number = int(disk.path.rsplit("Drive", 1)[1])
        windows = self.c.create_unicode_buffer(32768)
        length = self.windows_directory(windows, len(windows))
        require(0 < length < len(windows), "Cannot determine running OS directory")
        require(number not in self.path_disk_numbers(windows.value), "USB is the running OS disk")
        require(number not in self.path_disk_numbers(source_path), "Source image is on the USB disk")
        with contextlib.ExitStack() as locks:
            handle = self.open(disk.path, self.RW, 0x80000000)  # FILE_FLAG_WRITE_THROUGH
            try:
                require(self.inspect(handle, disk.path) == disk, "USB disk identity changed")
                known_volumes = set(self.volumes())
                volumes = self.target_volumes(number)
                for path in sorted(volumes):
                    volume = self.open(path, self.RW)
                    locks.callback(self.close, volume)
                    require(self.extents(volume) == {number}, "USB volume identity changed")
                    self.control(volume, self.LOCK_VOLUME)
                    self.control(volume, self.DISMOUNT_VOLUME)
                require(set(self.volumes()) == known_volumes, "Volume topology changed during locking")
                require(self.inspect(handle, disk.path) == disk, "USB disk identity changed after locking")
                fd = msvcrt.open_osfhandle(handle, os.O_RDWR | os.O_BINARY)
                handle = None  # The file descriptor now owns the handle.
                with os.fdopen(fd, "r+b", buffering=0) as stream:
                    yield stream
                    require(self.inspect(msvcrt.get_osfhandle(stream.fileno()), disk.path) == disk,
                            "USB disk identity changed while writing")
            finally:
                if handle is not None:
                    self.close(handle)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, nargs="?")
    parser.add_argument("--list", action="store_true", help="list eligible USB disks (never writes)")
    parser.add_argument("--target", help="exact USB disk path from --list")
    parser.add_argument("--dry-run", action="store_true", help="inspect and hash without opening for writing")
    parser.add_argument("--sha256", help="expected published SHA-256 of the entire image")
    args = parser.parse_args(argv)
    if args.list:
        if args.image or args.target or args.dry_run or args.sha256:
            parser.error("--list cannot be combined with write options")
    elif args.image is None or not args.target:
        parser.error("provide an image and an explicit --target from --list")
    try:
        if sys.platform == "win32":
            backend = Windows()
            disks, open_disk = backend.disks, backend.open_disk
        elif sys.platform.startswith("linux"):
            disks, open_disk = linux_disks, open_linux
        else:
            raise ValueError("Supported hosts are Linux, Windows and OS with Python installed")
        available = disks()
        if args.list:
            for disk in available:
                print(f"{disk.path}\t{disk.size:,} bytes\t{disk.model}\t{disk.sector}-byte sectors")
            if not available:
                print("No eligible removable USB disks found (check privileges and device support).")
            return 0
        disk = next((d for d in available if d.path == args.target), None)
        require(disk is not None, "Target is not an eligible removable USB disk from --list")
        path = args.image.resolve(strict=True)
        with path.open("rb", buffering=0) as source:
            size, checksum = inspect_image(source, path)
            check_target(disk, size)
            if args.sha256:
                require(re.fullmatch(r"[0-9a-fA-F]{64}", args.sha256) and checksum == args.sha256.lower(),
                        "Image SHA-256 does not match the published checksum")
            print(f"Image: {path}\nBytes: {size:,}\nSHA-256: {checksum}\n"
                  f"USB: {disk.path} ({disk.model}, {disk.size:,} bytes)")
            if args.dry_run:
                print("Dry run complete; no device was opened for writing.")
                return 0
            print("ALL files and partitions on the selected USB disk will be erased.")
            require(input(f"Type ERASE {disk.path} to continue: ") == f"ERASE {disk.path}", "Confirmation cancelled")
            require(disk in disks(), "USB identity changed during confirmation")
            with open_disk(disk, path) as target:
                flash(source, target, size, checksum, lambda f: os.fsync(f.fileno()))
            print("Verified. Safely eject the USB disk before unplugging it.")
            return 0
    except (OSError, ValueError, EOFError, subprocess.SubprocessError, AttributeError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Cancelled; any partially written USB is not verified.", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
