#!/usr/bin/env python3
"""Boot an OS 8 disk or installation ISO under QEMU without changing the source image."""

import argparse
import os
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--display", choices=("std", "virtio", "vmware"), default="virtio")
    parser.add_argument("--accel", choices=("auto", "kvm", "tcg"), default="auto")
    parser.add_argument("--disk-bus", choices=("sata", "virtio"), default="sata")
    parser.add_argument("--format", choices=("raw", "qcow2", "vhdx", "vpc"), default="raw")
    parser.add_argument("--iso", action="store_true", help="boot an installation CD instead of a disk")
    parser.add_argument("--ram", type=int, default=4096, help="memory in MiB")
    parser.add_argument("--smp", type=int, default=4)
    parser.add_argument("--uefi-code", type=Path, help="OVMF CODE image")
    parser.add_argument("--uefi-vars", type=Path, help="matching OVMF VARS template (copied)")
    parser.add_argument("--network", action="store_true", help="enable user-mode networking via virtio-net")
    parser.add_argument("--print-command", action="store_true")
    args = parser.parse_args()
    if not args.image.is_file():
        parser.error("image does not exist")
    if bool(args.uefi_code) != bool(args.uefi_vars):
        parser.error("supply both --uefi-code and --uefi-vars, or neither for BIOS")
    if args.uefi_code and (not args.uefi_code.is_file() or not args.uefi_vars.is_file()):
        parser.error("OVMF image or variable template does not exist")
    if args.smp < 1 or args.ram < 512:
        parser.error("--smp must be positive and --ram at least 512 MiB")

    accel = args.accel
    if accel == "auto":
        accel = "kvm" if os.access("/dev/kvm", os.R_OK | os.W_OK) else "tcg"
    if accel == "kvm" and not args.print_command and not os.access("/dev/kvm", os.R_OK | os.W_OK):
        parser.error("/dev/kvm is not accessible; use --accel tcg or configure KVM")
    qemu = shutil.which("qemu-system-x86_64") or "qemu-system-x86_64"
    cmd = [qemu, "-machine", "q35", "-accel", accel, "-cpu",
           "host" if accel == "kvm" else "max", "-m", str(args.ram),
           "-smp", str(args.smp), "-snapshot", "-vga", "none"]
    cmd += ["-device", {"std": "VGA", "virtio": "virtio-vga", "vmware": "vmware-svga"}[args.display]]
    cmd += ["-device", "qemu-xhci", "-device", "usb-tablet"]
    cmd += ["-nic", "user,model=virtio-net-pci" if args.network else "none"]

    def drive_path(path):
        return str(path.resolve()).replace(",", ",,")

    if args.iso or args.image.suffix.lower() == ".iso":
        cmd += ["-drive", f"file={drive_path(args.image)},format=raw,media=cdrom,if=ide,readonly=on", "-boot", "d"]
    else:
        drive = f"file={drive_path(args.image)},format={args.format}"
        if args.disk_bus == "virtio":
            cmd += ["-drive", drive + ",if=none,id=os8disk", "-device", "virtio-blk-pci,drive=os8disk"]
        else:
            cmd += ["-drive", drive + ",if=ide"]

    with tempfile.TemporaryDirectory(prefix="os8-qemu-") as directory:
        if args.uefi_code:
            variables = Path(directory) / "OVMF_VARS.fd"
            shutil.copyfile(args.uefi_vars, variables)
            cmd += ["-drive", f"if=pflash,unit=0,format=raw,readonly=on,file={drive_path(args.uefi_code)}",
                    "-drive", f"if=pflash,unit=1,format=raw,file={drive_path(variables)}"]
        if args.print_command:
            print(shlex.join(cmd))
            return 0
        if not shutil.which(qemu):
            parser.error("qemu-system-x86_64 is not installed")
        return subprocess.run(cmd, check=False).returncode


if __name__ == "__main__":
    raise SystemExit(main())
