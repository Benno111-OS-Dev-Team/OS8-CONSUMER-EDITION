# Intel Mac boot media

OS 8 supplies a dedicated GPT image and custom Startup Manager resources for Intel Macs. This is an EFI media compatibility feature, not a claim that the OS supports every Mac's hardware.

## Image and boot entry

Build the amd64 configuration with `ninja os8macimg`. The output is `bootloader/image/OS8.img` inside the build directory (also called `OS8-Mac-img-…` in the amd64 debug CI artifacts). The existing `bootloaderimg` target creates the same GPT disk, with a FAT32 EFI System Partition and a BCD store referencing the GPT disk and NTFS partition identifiers. The separate `liberntimg` target retains the existing PC BIOS/UEFI layout.

On a compatible Intel Mac, use an external disk containing the complete GPT image. Hold Option at startup and look for the OS 8 logo or EFI Boot. Do not write the disk image to any disk containing data you want to keep. Select the entry; this does not change the default startup disk.

The loader must match the firmware architecture: `EFI/BOOT/BOOTX64.EFI` for 64-bit Intel EFI, or `EFI/BOOT/BOOTIA32.EFI` for 32-bit Intel EFI. A 64-bit CPU does not imply 64-bit EFI on every early Intel Mac. Do not use the ARM64 generic UEFI image as an Apple Silicon boot image; Apple Silicon uses a different boot chain.

On a T2 Mac, Apple startup security and external media policies can block an unsigned OS. OS 8 does not bypass firmware policy or provide Apple signing. See [Apple's Startup Security Utility documentation](https://support.apple.com/en-us/102522). Firmware discovery, label rendering and boot completion still need validation on real Mac models; a firmware that ignores custom labels may show EFI Boot instead.

## Resources

The ROM's recognizable EFI entry uses the standard fallback path above. The resources are also present in the regular Intel build's FAT boot partition and the ISO EFI image; Intel Setup installs them when it owns the fallback loader, without overwriting an existing volume icon.

| File on the EFI System Partition | Purpose |
| --- | --- |
| `/.VolumeIcon.icns` | Original OS 8 logo in ICNS with classic RGB/alpha and PNG icon representations |
| `/EFI/BOOT/.disk_label` | OS 8 name, 12-pixel high indexed bitmap |
| `/EFI/BOOT/.disk_label_2x` | 24-pixel high high-density bitmap |
| `/EFI/BOOT/.disk_label.contentDetails` | OS 8 text for compatible pickers |

Generated disk images also place the label files beside the OS 8-specific loader directory. The source of the icon is `media/graphics/branding/os8-logo.png`. Regenerate the checked-in assets with `python3 scripts/render-os8-mac-resources.py` (ImageMagick 7 and DejaVu Sans Bold); ordinary builds do not need either.

The [rEFIt volume label format](https://refit.sourceforge.net/info/vollabel.html) documents the indexed bitmap and grayscale palette. The [T2 Linux Startup Manager guide](https://wiki.t2linux.org/guides/startup-manager/) documents EFI label and icon placement. The OpenCore disk label utility documents the high-density variant.
