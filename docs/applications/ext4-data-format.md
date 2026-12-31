# EXT4 data partition formatting

The existing read/write EXT4 driver is used for data volumes. Setup can create an empty, journalled EXT4 filesystem on a new, unformatted data partition. The Format dialog offers NTFS or EXT4, and the final installation summary identifies the chosen format. NTFS remains the default for operating system installations.

## Safety and supported layouts

`CanFormatExt4Data` offers the option only for newly allocated data partitions between 64 MiB and 2 TiB with 512-byte or 4 KiB sectors. The formatter uses 4 KiB filesystem blocks, an internal journal, a random UUID, and the driver-compatible EXT4 feature set. GPT partitions retain the existing basic-data classification; MBR partitions use the Linux partition type (0x83).

`Ext4Format` requires an unformatted (RAW) partition, opens it with write-through semantics, locks it before writing, rejects short or out-of-range I/O, and dismounts it before verifying that the EXT4 driver recognizes the new volume. RawFS does not forward flush requests, so unsupported flush controls are accepted only on this RAW/write-through path. Any other formatting or mount-verification failure aborts Setup. Formatting is destructive, not a conversion; do not use it to preserve existing data.

## Operating system upgrades

Setup rejects using an EXT4 format plan for the installation or system volume. It also rejects such plans during an OS upgrade. The boot loader currently reads NTFS, FAT/exFAT and CDFS and its offline updater writes NTFS. Supporting an existing OS installation on EXT4 will require an EXT4 boot path, a boot-time filesystem driver, compatible Windows security metadata and a verified, recoverable migration to a separate destination. An NTFS-to-EXT4 in-place conversion is not provided. The EFI partition stays FAT32.

## Validation

The host-native `ext4.mkfs` test formats real sparse images with 512-byte and 4 KiB sectors, checks each block bitmap against group and superblock free counts, verifies filesystem features and UUID and reads a file back after remount. It also injects a failure on the final format write and requires a failure result. The host test does not substitute for a Setup boot test or independent e2fsck verification.
