# Installing OS 8

> **English** | [中文](translations/zh-CN/INSTALL.md) | [Français](translations/fr-FR/INSTALL.md) | [Español](translations/es-ES/INSTALL.md) | [日本語](translations/ja-JP/INSTALL.md) | [العربية](translations/ar-MA/INSTALL.md) | [Українська](translations/uk-UA/INSTALL.md)

## Building the images

Set up the build environment and configure a build as described in [Building](README.md#building). Then build the image you need from the output folder, for example `output-Clang-amd64-debug`:

| Command | Creates | Use it to |
|---|---|---|
| `ninja liberntiso` | `OS8.iso` | Run OS 8 from a CD image, or start OS 8 Setup from it and install OS 8 on a disk. |
| `ninja liberntimg` | `OS8.img` | Boot a disk with OS 8 already installed. It boots with UEFI or BIOS. |
| `ninja liberntvhd` | `OS8.vhd`, `OS8.vhdx` | Use the same preinstalled disk in virtual machines: the VHD in VirtualBox and Hyper-V Generation 1, the VHDX in Hyper-V Generation 2, which does not take VHD disks. |

Each target builds everything it needs first, and the files are written to the output folder.

## Installing from the setup CD

Boot `OS8.iso` in a virtual machine or on a PC, and follow the instructions of OS 8 Setup. Setup lists the drives the way Windows Setup does, and can create, delete, format, shrink and extend partitions. It installs OS 8 on NTFS and creates the EFI system partition it needs.

In an EFI VM with an installed disk attached, mount `OS8.iso` as a virtual DVD and choose the DVD in the firmware's boot manager. VirtualBox's **Boot Device Order** setting applies to BIOS guests. [VirtualBox motherboard settings](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/working-with-vms.html#settings-motherboard)

## Upgrading an existing OS 8 or LiberNT installation

1. Back up your important files. Start the installed system and sign in as an administrator.
2. Insert the newer `OS8.iso` installation DVD, or attach it to the virtual machine as a virtual DVD. Open the media in Explorer and run `setup.exe` from its root.
3. Review the installed and media versions, confirm the upgrade, and allow Setup to prepare it. Do not remove the media while Setup is copying it.
4. Restart when prompted. The temporary upgrade boot entry installs the new system files before the desktop loads. Sign in as an administrator to finish registry and component configuration.

The upgrade targets the running installation only. It does not create, resize or format partitions. The existing update engine retains user profiles, account data and installed applications; the new build may still change system components. Internet access is not required.

Pre-OS 8 LiberNT builds can migrate through the same procedure if they use a supported native architecture, an NTFS system volume with the standard Windows directory and a compatible BCD boot configuration. Setup recognizes the old LiberNT kernel product name. OS 8-to-OS 8 upgrades reject the same or an older build when the installed build is known. A pending upgrade must be completed before starting another one.

For an unattended staging run from the media, use an elevated command prompt:

```bat
D:\setup.exe /auto upgrade /noreboot
```

Replace `D:` with the installation media's drive letter. This stages the upgrade without restarting automatically; restart manually to install it. Omit `/noreboot` for an automatic restart. Setup needs access to a readable raw ISO (such as the virtual DVD), not merely files copied from an ISO to a USB drive.

## Using the preinstalled disk

`OS8.img` needs no setup. Start it in a virtual machine such as QEMU, or write it to a USB drive or an SD card and boot the machine from it. Use `OS8.vhd` for virtual machines that take VHD disks, and `OS8.vhdx` for Hyper-V Generation 2 virtual machines, with Secure Boot turned off.

For a GRUB setup, present `OS8.img` as a disk device. GRUB's `loopback` can read the EFI loader inside the image. After the handoff, FreeLoader needs to access the image's boot configuration and system partition. [GRUB loopback booting](https://www.gnu.org/software/grub/manual/grub/html_node/Loopback-booting.html)

The preinstalled disk also carries OS 8 Setup. Run `C:\<architecture>\libernt.exe`, for example `C:\arm64\libernt.exe`, to install OS 8 on another disk from the running system.

## Help

For a hardware or driver problem, open **Device Manager** in **Control Panel**. If the affected device is listed, open its **Properties** and include the device name and **Device status** in your report.

If something goes wrong, report it in [Issues](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/issues) with the architecture, the build type, the commit you built and the steps that lead to the problem. Guides and notes are in the [Wiki](https://github.com/Benno111-OS-Dev-Team/OS8-CONSUMER-EDITION/tree/master/docs).

By default, OS 8 keeps kernel diagnostic logs at the root of the boot volume. `lastboot.log` is the latest log and `prevboot.log` is the previous one, when present.

To keep these two files under the Windows directory, create `%SystemRoot%\Logs`. Open **Settings → System → Boot loader**, select the OS 8 entry and edit **Kernel parameters**. Set the `DEBUGPORT` option to `DEBUGPORT=FILE:\SystemRoot\Logs\lastboot.log`, leaving the other parameters in place, and restart. If OS 8 cannot open that path, it retries before falling back to the boot-volume root.

To record driver load results, open **Settings → System → Boot loader**, select the OS 8 entry, enable **Boot log**, and restart. The driver list is in `%SystemRoot%\ntbtlog.txt`.
