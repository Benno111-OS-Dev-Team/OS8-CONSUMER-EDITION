# Windows multiboot and BitLocker

On UEFI systems, OS scans each discovered Windows Boot Manager EFI volume's
BCD display order and default object. Windows OS loader entries (not WinPE or
recovery tools) are listed separately, with an ordinal within each BCD store
and the existing disk/USB suffix. The original Windows Boot Manager entry
remains available, even when the BCD cannot be read or changed.

Select a Windows installation and press Enter to request it for the next boot.
Press F8 while that installation is highlighted to request the installed
Windows version's native advanced startup menu (including the Safe Mode
choices supported by that version). OS starts Microsoft's boot manager rather
than attempting to start winload directly. The documented BCD elements are
[BootSequence (0x24000002)](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/bcdedit--bootsequence)
and [AdvancedOptionsOneTime (0x260000c3)](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/bcd/bcdosloaderelementtypes).
Normal boot defaults and persistent Safe Mode settings are not changed.

The selected EFI volume must be writable and its BCD must be clean, have room
for the request, and have no existing pending boot sequence. A private hive
copy is validated and written only after preserving the original in
`BCD.OS8.pending` and, on the first attempt, `BCD.OS8.bak`. Failed writes are
rolled back and verified where possible. If power is interrupted during a
write, the pending recovery copy may remain; use Windows recovery to inspect
and repair the BCD before removing that file. A generic Windows Boot Manager
entry is always the fallback. BIOS and Open Firmware retain their existing
chainload behavior without per-installation BCD editing.

BitLocker NTFS-format volumes are recognized by the FVE boot-sector signature
(`-FVE-FS-`). A Windows entry whose OS device resolves to such a volume is
marked BitLocker. Setup recognizes the same signature and blocks installation
and direct formatting on that volume. Explicit disk erase/delete remains a
destructive user operation. This is recognition and boot interoperability,
not a native BitLocker unlock or decryption driver; removable BitLocker To Go
formats and other unrecognized volume layouts are not covered. Windows remains
responsible for TPM/PIN/recovery-key authentication. Changing the boot chain or
BCD settings can trigger BitLocker recovery; have the Windows recovery key
available before experimenting with a new boot manager. See
[Microsoft's BitLocker recovery guidance](https://learn.microsoft.com/en-us/windows/security/operating-system-security/data-protection/bitlocker/recovery-overview).
