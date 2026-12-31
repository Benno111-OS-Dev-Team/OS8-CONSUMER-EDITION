# USB installation media

`os8_media.py` writes the hybrid OS Setup ISO or the preinstalled OS raw disk image to a removable USB flash drive. It uses Python 3 (standard library only), Linux block-device APIs, or Windows Win32 storage APIs on Windows and OS. The release build publishes the standalone script as the `OS8-media-tool` build artifact; the installed OS also includes it in `%SystemRoot%\System32\oobe\os8_media.py`.

## Use

Extract the release ZIP before writing. Select the ISO for the intended CPU architecture to install OS; use `OS8.img` only when you want the preinstalled disk image, not the Setup wizard. The build's `native-mkdiskimg -cd` step prepares the ISO for USB boot on configurations with EFI platform support. Non-hybrid ISO images are rejected rather than being presented as bootable USB media.

On Linux, open a terminal, unmount the partitions on your USB drive, and run (replace `/dev/sdX` with the exact disk returned by the first command):

```sh
python3 os8_media.py --list
sudo python3 os8_media.py OS8.iso --target /dev/sdX --dry-run
sudo python3 os8_media.py OS8.iso --target /dev/sdX
```

On Windows or OS, use a command prompt running as administrator. Replace `PhysicalDriveN` with the exact device returned by `--list`:

```cmd
python os8_media.py --list
python os8_media.py OS8.iso --target \\.\PhysicalDriveN --dry-run
python os8_media.py OS8.iso --target \\.\PhysicalDriveN
```

On OS select **Python 3.14 runtime** during additional software installation, then reopen the command prompt to use the new PATH. To run the bundled media tool instead of downloading it separately, replace `os8_media.py` in the commands with `"%SystemRoot%\System32\oobe\os8_media.py"`. The runtime uses the official architecture-specific Python 3.14.11 installer with a pinned [published SHA-256](https://www.python.org/downloads/release/python-31411/), pip and the standard library. The ARM64 installer is upstream-experimental. It is an optional component, not a requirement for booting OS. The installer uses the existing package download, checksum and installation flow; an actual installation and interpreter launch on OS still need validation.

The tool never chooses a target automatically. The image must fit a 512-byte logical-sector removable USB disk. The writer refuses fixed/internal storage, unsuitable or unidentifiable devices, and mounted/held Linux partitions. On Windows and OS it checks that the target is neither the running OS disk nor the source-image disk, then locks and dismounts the target volumes. It refuses to write when storage mapping, locking or identity checks fail. Some USB drives present themselves as fixed disks or lack a stable device identity and will not be offered.

**Writing destroys the partitions and data in the overwritten area.** Inspect the image size, SHA-256 and device name; supply `--sha256` with the published image digest when available. `--dry-run` does not open a disk for writing or lock its volumes. A real write requires typing the full target path in the confirmation. The writer flushes the data and reads the written image range back to check its SHA-256. Safely eject only after verification. An interrupted or failed write is not verified. The writer preserves the image layout (including GPT offsets); it does not grow partitions to fill a larger USB disk.

## Validation

Run `python -m unittest discover -s scripts -p test_os8_media.py -v`. The tests use temporary files, mock storage descriptors and mock disk enumeration, never real disks. Windows/OS physical-disk locking, CPython installation, real USB writes and BIOS/UEFI booting require testing on the target operating systems and hardware. No browser sandbox or security policy is bypassed by these changes.
