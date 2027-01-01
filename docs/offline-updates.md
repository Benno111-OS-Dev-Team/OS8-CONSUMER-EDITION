# Offline OS updates

A successful x86 or amd64 nightly with an unsplit installer ISO ZIP also publishes an architecture-specific `OS8-...-update.exe` in GitHub Releases. Download the EXE on a connected computer, verify its SHA-256 using the release's checksum file, then copy it to the installed OS computer and run it as an administrator. The offline executable is an installer, not a downloader: it embeds the complete ZIP and needs no network connection on the target.

The release packager (`sdk/tools/make_offline_update.py`) adds a footer containing the inventory build, machine, ZIP length and ZIP SHA-256. OS Update checks the build and architecture, copies the package to its protected staging directory, and uses the same checksum, extraction, installation and completion flow as an online update. The embedded checksum detects corruption, not independently authenticated publishers; obtain the executable from the project's releases.

At Restart, the updater revalidates the staging request, selects the OS boot configuration store and writes a one-time boot sequence containing the staged loader and the installed system fallback. If the restart does not enter Setup, the next administrative login offers one retry. Existing boot-time rollback behavior remains in place. The boot-time installation engine currently supports NTFS system volumes and EFI loaders; offline packages do not add support for other boot-time filesystems or legacy BIOS.

For a new package, select the architecture matching the installed operating system. Older or equal inventory builds are rejected, and an ISO ZIP split into multiple release assets cannot be packaged as a single offline executable.
