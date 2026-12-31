/*
 * PROJECT:     LiberNT EXT4 formatter
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create a journalled EXT4 filesystem on a dedicated volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "format.h"
#include <ext4_errno.h>
#include <string.h>

bool
E4FormatGeometry(uint64_t Bytes, uint32_t SectorSize)
{
    return (SectorSize == 512 || SectorSize == 4096) &&
           Bytes >= E4_FORMAT_MIN_BYTES && Bytes <= E4_FORMAT_MAX_BYTES &&
           Bytes % SectorSize == 0;
}

int
E4FormatVolume(struct ext4_blockdev *Device, const uint8_t Uuid[16], const char *Label)
{
    struct ext4_mkfs_info Info = {0};
    struct ext4_fs Fs = {0};
    struct ext4_blockdev_iface *Interface;
    int Result, CloseResult;
    uint8_t Empty[4096] = {0};
    uint64_t LastBlock;
    uint32_t Sectors;

    if (!Device || !Device->bdif || !Uuid || !Label || strlen(Label) > 16)
        return EINVAL;
    Interface = Device->bdif;
    if (!E4FormatGeometry(Device->part_size, Interface->ph_bsize) ||
        Device->part_offset != 0 || Interface->ph_bcnt != Device->part_size / Interface->ph_bsize ||
        Interface->ph_refctr || !Interface->ph_bbuf ||
        !Interface->open || !Interface->close || !Interface->bread || !Interface->bwrite)
        return EINVAL;

    Info.block_size = 4096;
    Info.journal = true;
    Info.label = Label;
    memcpy(Info.uuid, Uuid, 16);

    Result = ext4_block_init(Device);
    if (Result != EOK)
        return Result;
    Sectors = sizeof(Empty) / Interface->ph_bsize;
    LastBlock = Interface->ph_bcnt - Sectors;
    Result = Interface->bwrite(Device, Empty, 0, Sectors);
    if (Result == EOK)
        Result = Interface->bwrite(Device, Empty, LastBlock, Sectors);
    CloseResult = ext4_block_fini(Device);
    if (Result == EOK)
        Result = CloseResult;
    if (Result != EOK)
        return Result;
    return ext4_mkfs(&Fs, Device, &Info, F_SET_EXT4);
}
