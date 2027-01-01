#!/usr/bin/env python3
"""Append an architecture-specific ISO ZIP to the native OS Update PE."""
import argparse
import hashlib
import pathlib
import struct
import tempfile
import zipfile

MAGIC = b"OS8UPD01"
MACHINES = {"amd64": 0x8664, "i386": 0x14C}
FOOTER = struct.Struct("<8sIIQ64s")
CHUNK = 1024 * 1024
RELEASE_LIMIT = 2_000_000_000


def make_package(executable, archive, output, build, arch):
    if not 0 < build <= 0xFFFFFFFF:
        raise ValueError("Invalid OS inventory build number")
    machine = MACHINES[arch]
    with executable.open("rb") as source:
        if source.read(2) != b"MZ":
            raise ValueError("Updater is not a PE executable")
        source.seek(0x3C)
        offset, = struct.unpack("<I", source.read(4))
        source.seek(offset)
        if source.read(4) != b"PE\0\0" or struct.unpack("<H", source.read(2))[0] != machine:
            raise ValueError("Updater architecture does not match package")
        source.seek(0)
        with zipfile.ZipFile(archive) as image:
            files = [entry for entry in image.infolist() if not entry.is_dir()]
            if len(files) != 1 or not files[0].filename.lower().endswith(".iso"):
                raise ValueError("Expected one installation ISO in the ZIP")
        size = archive.stat().st_size
        if size + executable.stat().st_size + FOOTER.size >= RELEASE_LIMIT:
            print("Offline update exceeds the single-release-asset size limit; skipped.")
            return
        digest = hashlib.sha256()
        with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as target:
            temporary = pathlib.Path(target.name)
            try:
                while chunk := source.read(CHUNK):
                    target.write(chunk)
                with archive.open("rb") as payload:
                    while chunk := payload.read(CHUNK):
                        target.write(chunk)
                        digest.update(chunk)
                target.write(FOOTER.pack(MAGIC, build, machine, size, digest.hexdigest().encode("ascii")))
                target.flush()
                target.close()
                temporary.replace(output)
            finally:
                temporary.unlink(missing_ok=True)
    print(f"Packaged offline update: {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=pathlib.Path, required=True)
    parser.add_argument("--archive", type=pathlib.Path, required=True)
    parser.add_argument("--output", type=pathlib.Path, required=True)
    parser.add_argument("--build", type=int, required=True)
    parser.add_argument("--arch", choices=MACHINES, required=True)
    args = parser.parse_args()
    make_package(args.exe, args.archive, args.output, args.build, args.arch)


if __name__ == "__main__":
    main()
