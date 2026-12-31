# Installation media upgrades

An upgrade launched through the root `setup.exe` uses the existing offline update engine. It stages the media on the currently running OS 8 or LiberNT system rather than installing alongside that system or replacing loaded files.

## Eligibility

`GetKernelProduct` recognizes the kernel product names used by OS 8 and pre-rebrand LiberNT. `CheckRunningUpgrade` requires matching native architecture, an NTFS volume, the standard Windows directory, sufficient staging space and a readable BCD store. `CanUpgradeBuild` rejects a known same or newer OS 8 build; LiberNT build numbers belong to a different version sequence. The media must contain an OS 8 kernel and upgrade inventory and expose its ISO sectors. Live sessions do not qualify.

## Staging and completion

`PrepareRunningUpgrade` and the online update agent share `AcquireUpdateStageLock`. The media path requires a fresh SYSTEM/Administrators-only staging directory, copies the full ISO, verifies its SHA-256, checks the staged inventory against the selected media, and extracts the native boot loader for the existing firmware (winload.efi or winload.exe). The local request uses `Source=Media` and no online release tag. The online agent must not overwrite such a request.

Only after verification does Setup register the post-upgrade completion command and make the temporary BCD entry the default. The entry clones the running installation's configuration. If staging fails, Setup restores the previous boot entry and deletes its own staging files; if boot-entry removal fails, it retains the image and loader. Setup never deletes an existing staging directory to make room.

The existing boot loader checks the staged image hash and performs the offline replacement, with inventory-based backups and rollback of system files. It does not format the volume. At administrator logon, the existing `lntupdate.exe /complete` path verifies the installed image, migrates registry and component configuration, refreshes the UEFI boot manager where applicable, restores the normal boot selection and removes staging files. Legacy systems with no prior inventory may retain obsolete system files. Compatibility with every historical LiberNT build is not established by the host tests.

The installer does not convert an existing OS volume to EXT4. See [EXT4 data partition formatting](ext4-data-format.md) for the separate new-data-volume option.
