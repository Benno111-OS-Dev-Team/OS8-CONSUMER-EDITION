/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate the native EXT4 formatter on disk images
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "e4core.h"
#include "format.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static int Fd;
static uint64_t ImageSize;
static int OutOfBounds;
static int FailWrite;
static unsigned Writes;
static unsigned FormatWrites;

void ext4_port_dbg(const char *Fmt, ...) { (void)Fmt; }
void ext4_port_assert_fail(const char *File, int Line)
{
    fprintf(stderr, "assert %s:%d\n", File, Line);
    abort();
}
static int DevOpen(struct ext4_blockdev *Device) { (void)Device; return EOK; }
static int DevClose(struct ext4_blockdev *Device) { (void)Device; return EOK; }
static int DevRead(struct ext4_blockdev *Device, void *Buffer, uint64_t Sector, uint32_t Count)
{
    uint32_t Size = Device->bdif->ph_bsize;
    if (Sector > ImageSize / Size || Count > ImageSize / Size - Sector)
    { OutOfBounds = 1; return EIO; }
    return pread(Fd, Buffer, (size_t)Count * Size, (off_t)(Sector * Size)) == (ssize_t)((size_t)Count * Size) ? EOK : EIO;
}
static int DevWrite(struct ext4_blockdev *Device, const void *Buffer, uint64_t Sector, uint32_t Count)
{
    uint32_t Size = Device->bdif->ph_bsize;
    if (Sector > ImageSize / Size || Count > ImageSize / Size - Sector)
    { OutOfBounds = 1; return EIO; }
    Writes++;
    if (FailWrite && Writes >= (unsigned)FailWrite) return EIO;
    return pwrite(Fd, Buffer, (size_t)Count * Size, (off_t)(Sector * Size)) == (ssize_t)((size_t)Count * Size) ? EOK : EIO;
}

static int Run(uint32_t SectorSize, uint64_t Bytes)
{
    uint8_t SectorBuffer[4096];
    struct ext4_blockdev_iface Iface = { .open = DevOpen, .close = DevClose, .bread = DevRead, .bwrite = DevWrite,
                                       .ph_bsize = SectorSize, .ph_bbuf = SectorBuffer, .ph_bcnt = Bytes / SectorSize };
    struct ext4_blockdev Device = { .bdif = &Iface, .part_size = Bytes };
    struct ext4_mkfs_info Info = { .block_size = 4096, .journal = true, .label = "OS8 test", .uuid = { 1, 2, 3, 4 } };
    E4_VOLUME Volume = {0};
    E4_STATFS Stat;
    E4_ATTR Attr = {0};
    uint32_t Inode, Found, File, Mapped;
    uint64_t Physical;
    bool Fresh;
    uint8_t Payload[4096];
    uint64_t Free = 0;
    uint32_t Groups, Index;
    uint8_t Bitmap[4096];
    uint32_t BlockSize;
    ImageSize = Bytes;
    OutOfBounds = 0;
    CHECK(ftruncate(Fd, 0) == 0 && ftruncate(Fd, Bytes) == 0);
    memset(SectorBuffer, 0xA5, sizeof(SectorBuffer));
    CHECK(pwrite(Fd, SectorBuffer, sizeof(SectorBuffer), 0) == sizeof(SectorBuffer));
    CHECK(pwrite(Fd, SectorBuffer, sizeof(SectorBuffer), Bytes - sizeof(SectorBuffer)) == sizeof(SectorBuffer));
    Writes = 0;
    CHECK(E4FormatVolume(&Device, Info.uuid, Info.label) == EOK);
    FormatWrites = Writes;
    CHECK(!OutOfBounds);
    CHECK(pread(Fd, SectorBuffer, 1024, 0) == 1024);
    for (Index = 0; Index < 1024; Index++) CHECK(SectorBuffer[Index] == 0);
    CHECK(pread(Fd, SectorBuffer, sizeof(SectorBuffer), Bytes - sizeof(SectorBuffer)) == sizeof(SectorBuffer));
    for (Index = 0; Index < sizeof(SectorBuffer); Index++) CHECK(SectorBuffer[Index] == 0);
    Volume.Device.bdif = &Iface;
    Volume.Device.part_size = Bytes;
    CHECK(E4Mount(&Volume, false, 32) == EOK);
    CHECK(E4StatFs(&Volume, &Stat) == EOK);
    CHECK(Stat.Blocks <= Bytes / 4096 && Stat.FreeBlocks < Stat.Blocks);
    CHECK(ext4_sb_feature_com(&Volume.Fs.sb, EXT4_FCOM_HAS_JOURNAL));
    CHECK(ext4_sb_feature_com(&Volume.Fs.sb, EXT4_FCOM_EXT_ATTR));
    CHECK(!ext4_sb_feature_incom(&Volume.Fs.sb, EXT4_FINCOM_CSUM_SEED));
    CHECK(!strcmp(Stat.Label, "OS8 test") && !memcmp(Stat.Uuid, Info.uuid, 16));
    CHECK(E4Lookup(&Volume, E4_ROOT_INODE, "lost+found", 10, &Found, NULL) == EOK);
    BlockSize = Volume.BlockSize;
    Groups = ext4_block_group_cnt(&Volume.Fs.sb);
    for (Index = 0; Index < Groups; Index++)
    {
        struct ext4_block_group_ref Ref;
        uint32_t Count = 0, Bit, Valid;
        uint64_t Start = (uint64_t)Index * ext4_get32(&Volume.Fs.sb, blocks_per_group);
        uint64_t Address;
        CHECK(ext4_fs_get_block_group_ref(&Volume.Fs, Index, &Ref) == EOK);
        Address = ext4_bg_get_block_bitmap(Ref.block_group, &Volume.Fs.sb);
        CHECK(Address >= Start && Address < Stat.Blocks);
        CHECK(ext4_block_readbytes(&Volume.Device, Address * BlockSize, Bitmap, BlockSize) == EOK);
        Valid = (uint32_t)(Stat.Blocks - Start > BlockSize * 8 ? BlockSize * 8 : Stat.Blocks - Start);
        for (Bit = 0; Bit < Valid; Bit++) if (!(Bitmap[Bit / 8] & (1u << (Bit % 8)))) Count++;
        CHECK(Count == ext4_bg_get_free_blocks_count(Ref.block_group, &Volume.Fs.sb));
        Free += Count;
        CHECK(ext4_fs_put_block_group_ref(&Ref) == EOK);
    }
    CHECK(Free == Stat.FreeBlocks);
    Attr.Mode = E4_S_IFDIR | 0755;
    CHECK(E4Create(&Volume, E4_ROOT_INODE, "Windows", 7, &Attr, &Inode) == EOK);
    Attr.Mode = E4_S_IFREG | 0644;
    CHECK(E4Create(&Volume, Inode, "payload", 7, &Attr, &File) == EOK);
    CHECK(E4Begin(&Volume) == EOK);
    CHECK(E4Map(&Volume, File, 0, 1, true, &Physical, &Mapped, &Fresh) == EOK && Mapped == 1 && Fresh);
    CHECK(E4GrowSize(&Volume, File, sizeof(Payload)) == EOK);
    CHECK(E4End(&Volume, EOK) == EOK);
    memset(Payload, 0x5C, sizeof(Payload));
    CHECK(ext4_block_writebytes(&Volume.Device, Physical * BlockSize, Payload, sizeof(Payload)) == EOK);
    CHECK(E4Unmount(&Volume) == EOK);
    memset(&Volume, 0, sizeof(Volume));
    Volume.Device.bdif = &Iface;
    Volume.Device.part_size = Bytes;
    CHECK(E4Mount(&Volume, true, 32) == EOK);
    CHECK(E4Lookup(&Volume, E4_ROOT_INODE, "Windows", 7, &Found, NULL) == EOK && Found == Inode);
    CHECK(E4Lookup(&Volume, Found, "payload", 7, &File, NULL) == EOK);
    CHECK(E4GetAttr(&Volume, File, &Attr) == EOK && Attr.Size == sizeof(Payload));
    CHECK(E4Map(&Volume, File, 0, 1, false, &Physical, &Mapped, NULL) == EOK && Mapped == 1);
    CHECK(ext4_block_readbytes(&Volume.Device, Physical * BlockSize, Payload, sizeof(Payload)) == EOK);
    for (Index = 0; Index < sizeof(Payload); Index++) CHECK(Payload[Index] == 0x5C);
    CHECK(E4Unmount(&Volume) == EOK && !OutOfBounds);
    return 0;
}

static int FailedFormat(void)
{
    uint8_t SectorBuffer[512];
    struct ext4_blockdev_iface Iface = { .open = DevOpen, .close = DevClose, .bread = DevRead, .bwrite = DevWrite,
                                       .ph_bsize = 512, .ph_bbuf = SectorBuffer, .ph_bcnt = ImageSize / 512 };
    struct ext4_blockdev Device = { .bdif = &Iface, .part_size = ImageSize };
    struct ext4_mkfs_info Info = { .block_size = 4096, .journal = true, .label = "OS8 test", .uuid = { 1, 2, 3, 4 } };
    CHECK(ftruncate(Fd, 0) == 0 && ftruncate(Fd, ImageSize) == 0);
    Writes = 0;
    FailWrite = FormatWrites;
    CHECK(E4FormatVolume(&Device, Info.uuid, Info.label) != EOK);
    CHECK(!OutOfBounds && Iface.ph_refctr == 0);
    FailWrite = 0;
    return 0;
}

int main(void)
{
    char Path[] = "/tmp/os8-ext4-mkfs-XXXXXX";
    Fd = mkstemp(Path);
    CHECK(Fd >= 0);
    CHECK(!E4FormatGeometry(0, 512));
    CHECK(!E4FormatGeometry(E4_FORMAT_MIN_BYTES, 0));
    CHECK(!E4FormatGeometry(E4_FORMAT_MIN_BYTES, 1024));
    CHECK(!E4FormatGeometry(E4_FORMAT_MIN_BYTES - 1, 512));
    CHECK(!E4FormatGeometry(E4_FORMAT_MAX_BYTES + 512, 512));
    CHECK(E4FormatGeometry(E4_FORMAT_MAX_BYTES, 4096));
    unlink(Path);
    CHECK(Run(512, 64ULL * 1024 * 1024) == 0);
    CHECK(FailedFormat() == 0);
    CHECK(Run(4096, 160ULL * 1024 * 1024) == 0);
    CHECK(Run(512, 450ULL * 1024 * 1024) == 0);
    close(Fd);
    puts("EXT4 formatter: 3 layouts passed");
    return 0;
}
