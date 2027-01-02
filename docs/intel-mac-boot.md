# Intel Mac boot media

OS supplies a dedicated GPT image and custom Startup Manager resources for Intel Macs. This is an EFI media compatibility feature, not a claim that the OS supports every Mac's hardware.

## Image and boot entry

Build the amd64 configuration with `ninja os8macimg`. The output is `bootloader/image/OS8.img` inside the build directory (also called `OS8-Mac-img-…` in the amd64 debug CI artifacts). The existing `bootloaderimg` target creates the same GPT disk, with a FAT32 EFI System Partition and a BCD store referencing the GPT disk and NTFS partition identifiers. The separate `liberntimg` target retains the existing PC BIOS/UEFI layout.

On a compatible Intel Mac, use an external disk containing the complete GPT image. Hold Option at startup and look for the OS logo or EFI Boot. Do not write the disk image to any disk containing data you want to keep. Select the entry; this does not change the default startup disk.

The loader must match the firmware architecture: `EFI/BOOT/BOOTX64.EFI` for 64-bit Intel EFI, or `EFI/BOOT/BOOTIA32.EFI` for 32-bit Intel EFI. A 64-bit CPU does not imply 64-bit EFI on every early Intel Mac. Do not use the ARM64 generic UEFI image as an Apple Silicon boot image; Apple Silicon uses a different boot chain.

On a T2 Mac, Apple startup security and external media policies can block an unsigned OS. OS does not bypass firmware policy or provide Apple signing. See [Apple's Startup Security Utility documentation](https://support.apple.com/en-us/102522). Firmware discovery, label rendering and boot completion still need validation on real Mac models; a firmware that ignores custom labels may show EFI Boot instead.

## Resources

The ROM's recognizable EFI entry uses the standard fallback path above. The resources are also present in the regular Intel build's FAT boot partition and the ISO EFI image; Intel Setup installs them when it owns the fallback loader, without overwriting an existing volume icon.

| File on the EFI System Partition | Purpose |
| --- | --- |
| `/.VolumeIcon.icns` | Original OS logo in ICNS with classic RGB/alpha and PNG icon representations |
| `/EFI/BOOT/.disk_label` | OS name, 12-pixel high indexed bitmap |
| `/EFI/BOOT/.disk_label_2x` | 24-pixel high high-density bitmap |
| `/EFI/BOOT/.disk_label.contentDetails` | OS text for compatible pickers |

Generated disk images also place the label files beside the OS-specific loader directory. The source of the icon is `media/graphics/branding/os8-logo.png`. Regenerate the checked-in assets with `python3 scripts/render-os8-mac-resources.py` (ImageMagick 7 and DejaVu Sans Bold); ordinary builds do not need either.

The [rEFIt volume label format](https://refit.sourceforge.net/info/vollabel.html) documents the indexed bitmap and grayscale palette. The [T2 Linux Startup Manager guide](https://wiki.t2linux.org/guides/startup-manager/) documents EFI label and icon placement. The OpenCore disk label utility documents the high-density variant.

## Diagnosing installation media and startup stalls

In OS Boot Manager, open Settings and choose USB diagnostics (F2 in the text-mode boot menu). The boot media read test measures up to 32 MiB of block reads and attempts to read the boot configuration file from the same volume. The detected USB disks test reads firmware-identified USB disks without writing to them. Some firmware and virtual ISO loaders do not identify their underlying USB hardware; in that case use the boot media test. Read and write rates are approximate and may be unavailable when the firmware clock is too coarse or fails.

The optional write test requires confirmation and only creates `OS8-USB-DIAG.TMP` on a writable UEFI boot volume positively identified as USB. It skips a pre-existing or inaccessible path, writes 4 MiB, flushes and verifies the contents, then deletes the test file. If deletion fails or startup is interrupted, the test file may remain and can be removed manually. It does not write raw sectors or test native OS USB drivers.

The boot manager reports the selected entry, loader file read, image verification, UEFI LoadImage and StartImage before invoking each operation. The OS loader reports entry, configuration and RAM disk preparation, installation image reads, file loading, driver loading and the transition out of UEFI boot services. Verbose startup (or the F10 `VERBOSEBOOT` option) uses a local scrolling graphics console when GOP is available and firmware text otherwise. Normal OS boots also show concise checkpoints. If firmware stops responding within an operation, the last displayed checkpoint identifies the attempted operation; the bootloader cannot force a synchronous firmware call to return. Final kernel display still depends on the kernel and graphics driver.


### USB installation compatibility

For installation ISOs, the UEFI reader retries failed reads with smaller, aligned transfers. If WIM metadata or file-tree validation fails while reading an ISO, the loader makes one fresh attempt before allocating the RAM disk: it re-reads the ISO descriptors and WIM with 32 KiB transfers into a low-memory bounce buffer, bypassing the block cache. WIM metadata SHA-1 is checked before walking its file tree; validation is never disabled.

To request this conservative ISO path immediately, press F10 on the installation boot entry and append `USBCOMPAT` (optionally with `VERBOSEBOOT`). It is read-only and can be slower than normal boot. Verbose output now identifies the WIM validation stage, offending file/resource when known, and failed read offsets, lengths, and UEFI status codes. This does not bypass firmware policy or repair damaged USB media, and a synchronous firmware call that hangs cannot be retried until it returns.


### Advanced setup messages

Choose **Advanced setup messages** under startup settings (or append `SETUPMESSAGES` in the F10 boot option editor). This keeps the raised OS logo and gray, rounded progress bar, showing the most recent loader and kernel checkpoint below it. Unlike verbose startup, the named menu profile requests no kernel debugger. Verbose startup and USB diagnostics retain their scrolling display.

A fresh interactive installation now boots into system setup before the first sign-in. It completes system component registration, asks for regional preferences, optional services (OS Update checks, printing and file sharing), additional software and the first administrator account. Single-user automatic sign-in is optional; shared computers require a password. Failed or cancelled first-boot setup stays pending and Winlogon offers a retry or restart. Existing installations and unattended setup retain their prior installation flow.

## 2009 iMac (GeForce 9400M) device support

* The OS Basic Ethernet miniport includes an experimental native NVIDIA MCP79
  backend for PCI IDs 10de:0ab0–0ab3. The 2009 GeForce 9400M iMac uses this
  chipset on known configurations. The backend uses polled 40-bit DMA rings,
  standard MII PHY negotiation, unicast/broadcast/multicast receive, and
  standard MTU; it does not offer checksum/segmentation offload or jumbo
  frames. A bounded PHY probe fails the device rather than inventing a MAC
  address or trying to drive an unknown controller. Register and descriptor
  reference: [FreeBSD nfe](https://github.com/freebsd/freebsd-src/tree/main/sys/dev/nfe)
  (ISC). Native Broadcom controllers on other iMac variants are not covered.
* Basic Ethernet also offers lower-priority compatible-ID matches for the
  Intel gigabit and 2.5 GbE controllers implemented in the shared basicnic
  Intel backend. A vendor-specific driver remains preferred.
* On Intel Mac EFI firmware that does not publish usable GOP scanout, the
  loader checks Apple Framebuffer Info and validates the firmware's address,
  size, depth and pitch before handing the existing BGRA scanout to Basic
  Display. The interface definition is documented in
  [OpenCorePkg](https://github.com/acidanthera/OpenCorePkg/blob/master/Include/Apple/Protocol/AppleFramebufferInfo.h).
  This is firmware-initialized display support with software rendering, not
  accelerated NVIDIA 9400M graphics, independent mode-setting or external
  display support. The firmware must expose GOP or Apple Framebuffer Info.
  These paths still require confirmation on the physical iMac.

### EFI display-driver compatibility workaround

Intel iMacs can have a valid firmware framebuffer without a PCI device path
for the graphics adapter. On Intel EFI boots identified as an iMac by
SMBIOS, the loader now attempts to associate such a framebuffer with the
one display controller whose firmware-reported PCI memory BAR contains
the entire framebuffer. It skips ambiguous matches and never probes or
reprograms PCI BARs. This avoids giving the display stack the wrong POST
display owner. Existing valid firmware PCI paths and BIOS boots are unchanged.

If a display driver still fails to initialize because legacy VGA/PCI decode
was not enabled by EFI, select the OS or Setup boot entry, press F10 and
append:

    IMACDISPLAYCOMPAT VERBOSEBOOT

The optional setting uses the EFI PCI I/O protocol's Attributes operation to
enable only the missing, supported memory, I/O and legacy VGA forwarding
attributes on the verified boot display controller. It requests no DMA/bus
mastering, executes no video ROM, and does not change PCI BAR addresses.
The setting is ignored on non-Intel-iMac EFI systems and skipped if no valid
framebuffer or unique, single VGA adapter can be established. If the firmware
rejects the request, the loader attempts to undo only the newly requested
attributes and continues the boot. The verbose log reports whether the
display was identified and whether the attributes changed or were skipped.

The firmware interface and resource descriptors are specified in
[UEFI 2.10, section 14.4](https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html).
The option is experimental and may not fix cases where the GPU requires a
video BIOS POST or a vendor-specific driver. Remove the option and reboot to
use the usual EFI path. No firmware image or NVRAM variable is written.
