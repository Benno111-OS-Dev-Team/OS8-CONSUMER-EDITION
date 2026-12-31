/*
 * PROJECT:     LiberNT Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native locked-volume adapter for the EXT4 formatter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "precomp.h"
#include <fmifs/fmifs.h>
#include <csprng.h>
#include <ntdddisk.h>
#include <winioctl.h>
#include "ext4format.h"

#pragma push_macro("SLIST_ENTRY")
#undef SLIST_ENTRY
#include <format.h>
#include <ext4_errno.h>
#undef SLIST_ENTRY
#pragma pop_macro("SLIST_ENTRY")

#ifndef FSCTL_ALLOW_EXTENDED_DASD_IO
#define FSCTL_ALLOW_EXTENDED_DASD_IO CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 32, METHOD_NEITHER, FILE_ANY_ACCESS)
#endif

typedef struct _EXT4_FORMAT_CONTEXT
{
    HANDLE Handle;
    ULONGLONG Length;
    ULONG SectorSize;
    NTSTATUS Status;
} EXT4_FORMAT_CONTEXT;

void *ext4_user_malloc(size_t Size)
{
    return RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
}

void *ext4_user_calloc(size_t Count, size_t Size)
{
    if (Size && Count > (SIZE_T)-1 / Size)
        return NULL;
    return RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Count * Size);
}

void ext4_user_free(void *Block)
{
    if (Block) RtlFreeHeap(RtlGetProcessHeap(), 0, Block);
}

void *ext4_user_realloc(void *Block, size_t Size)
{
    if (!Block) return ext4_user_malloc(Size);
    if (!Size) { ext4_user_free(Block); return NULL; }
    return RtlReAllocateHeap(RtlGetProcessHeap(), 0, Block, Size);
}

void ext4_port_dbg(const char *Format, ...)
{
    UNREFERENCED_PARAMETER(Format);
}

void ext4_port_assert_fail(const char *File, int Line)
{
    DbgPrint("EXT4 formatter assertion: %s:%d\n", File, Line);
    RtlRaiseStatus(STATUS_ASSERTION_FAILURE);
}

static int Ext4DeviceOpenClose(struct ext4_blockdev *Device)
{
    UNREFERENCED_PARAMETER(Device);
    return EOK;
}

static int
Ext4DeviceIo(struct ext4_blockdev *Device, PVOID Buffer, uint64_t Sector, uint32_t Count, BOOLEAN Write)
{
    EXT4_FORMAT_CONTEXT *Context = Device->bdif->p_user;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    ULONGLONG Sectors = Context->Length / Context->SectorSize;
    ULONG Length;
    NTSTATUS Status;

    if (!NT_SUCCESS(Context->Status)) return EIO;
    if (Sector > Sectors || Count > Sectors - Sector || Count > MAXULONG / Context->SectorSize)
    {
        Context->Status = STATUS_INVALID_PARAMETER;
        return EIO;
    }
    Length = Count * Context->SectorSize;
    Offset.QuadPart = Sector * Context->SectorSize;
    if (Write)
        Status = NtWriteFile(Context->Handle, NULL, NULL, NULL, &IoStatus, Buffer, Length, &Offset, NULL);
    else
        Status = NtReadFile(Context->Handle, NULL, NULL, NULL, &IoStatus, Buffer, Length, &Offset, NULL);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Context->Handle, FALSE, NULL);
        if (NT_SUCCESS(Status)) Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status) && IoStatus.Information != Length)
        Status = STATUS_DEVICE_DATA_ERROR;
    if (!NT_SUCCESS(Status))
    {
        Context->Status = Status;
        return EIO;
    }
    return EOK;
}

static int Ext4DeviceRead(struct ext4_blockdev *Device, void *Buffer, uint64_t Sector, uint32_t Count)
{
    return Ext4DeviceIo(Device, Buffer, Sector, Count, FALSE);
}

static int Ext4DeviceWrite(struct ext4_blockdev *Device, const void *Buffer, uint64_t Sector, uint32_t Count)
{
    return Ext4DeviceIo(Device, (PVOID)Buffer, Sector, Count, TRUE);
}

static BOOLEAN
Ext4VolumeHasFileSystem(HANDLE Handle, PCWSTR Name)
{
    IO_STATUS_BLOCK IoStatus;
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION Info;
        WCHAR Extra[16];
    } Buffer;
    UNICODE_STRING Expected, Actual;
    NTSTATUS Status = NtQueryVolumeInformationFile(Handle, &IoStatus, &Buffer, sizeof(Buffer), FileFsAttributeInformation);
    if (!NT_SUCCESS(Status) || Buffer.Info.FileSystemNameLength > sizeof(Buffer) - FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName))
        return FALSE;
    RtlInitUnicodeString(&Expected, Name);
    Actual.Length = Actual.MaximumLength = (USHORT)Buffer.Info.FileSystemNameLength;
    Actual.Buffer = Buffer.Info.FileSystemName;
    return !(Buffer.Info.FileSystemAttributes & FILE_READ_ONLY_VOLUME) && RtlEqualUnicodeString(&Expected, &Actual, TRUE);
}

static NTSTATUS Ext4FsControl(HANDLE Handle, ULONG Code)
{
    IO_STATUS_BLOCK IoStatus;
    return NtFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, Code, NULL, 0, NULL, 0);
}

BOOLEAN
NTAPI
Ext4Format(
    IN PUNICODE_STRING DriveRoot,
    IN PFMIFSCALLBACK Callback,
    IN BOOLEAN QuickFormat,
    IN BOOLEAN BackwardCompatible,
    IN MEDIA_TYPE MediaType,
    IN PUNICODE_STRING Label,
    IN ULONG ClusterSize)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    DISK_GEOMETRY Geometry;
    PARTITION_INFORMATION_EX Partition;
    EXT4_FORMAT_CONTEXT Context = {0};
    struct ext4_blockdev_iface Interface = {0};
    struct ext4_blockdev Device = {0};
    uint8_t SectorBuffer[4096], Uuid[16];
    CHAR Utf8Label[17] = {0};
    ULONG LabelBytes = 0, Percent = 0;
    NTSTATUS Status;
    BOOLEAN Locked = FALSE, Success = FALSE;

    UNREFERENCED_PARAMETER(MediaType);
    if (!DriveRoot || !QuickFormat || BackwardCompatible || (ClusterSize && ClusterSize != 4096))
        return FALSE;
    if (Label && Label->Length)
    {
        Status = RtlUnicodeToUTF8N(Utf8Label, 16, &LabelBytes, Label->Buffer, Label->Length);
        if (!NT_SUCCESS(Status) || LabelBytes > 16) return FALSE;
        Utf8Label[LabelBytes] = 0;
    }
    if (!RosCsprngFill(Uuid, sizeof(Uuid))) return FALSE;
    Uuid[6] = (Uuid[6] & 0x0F) | 0x40;
    Uuid[8] = (Uuid[8] & 0x3F) | 0x80;

    InitializeObjectAttributes(&Attributes, DriveRoot, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Context.Handle, FILE_GENERIC_READ | FILE_GENERIC_WRITE | SYNCHRONIZE,
                        &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH);
    if (!NT_SUCCESS(Status)) return FALSE;

    if (!Ext4VolumeHasFileSystem(Context.Handle, L"RAW")) goto Done;

    Status = NtDeviceIoControlFile(Context.Handle, NULL, NULL, NULL, &IoStatus,
                                   IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry));
    if (!NT_SUCCESS(Status)) goto Done;
    Status = NtDeviceIoControlFile(Context.Handle, NULL, NULL, NULL, &IoStatus,
                                   IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0, &Partition, sizeof(Partition));
    if (!NT_SUCCESS(Status) || Partition.PartitionLength.QuadPart <= 0 || !Partition.PartitionNumber) goto Done;
    Context.SectorSize = Geometry.BytesPerSector;
    Context.Length = Partition.PartitionLength.QuadPart;
    if (!E4FormatGeometry(Context.Length, Context.SectorSize)) goto Done;

    Status = Ext4FsControl(Context.Handle, FSCTL_LOCK_VOLUME);
    if (!NT_SUCCESS(Status))
    {
        if (Callback) Callback(VOLUMEINUSE, 0, NULL);
        goto Done;
    }
    Locked = TRUE;
    Status = Ext4FsControl(Context.Handle, FSCTL_ALLOW_EXTENDED_DASD_IO);
    if (!NT_SUCCESS(Status) && Status != STATUS_INVALID_PARAMETER &&
        Status != STATUS_INVALID_DEVICE_REQUEST && Status != STATUS_NOT_SUPPORTED) goto Done;
    if (Callback && !Callback(PROGRESS, 0, &Percent)) goto Done;

    Interface.open = Ext4DeviceOpenClose;
    Interface.close = Ext4DeviceOpenClose;
    Interface.bread = Ext4DeviceRead;
    Interface.bwrite = Ext4DeviceWrite;
    Interface.ph_bsize = Context.SectorSize;
    Interface.ph_bcnt = Context.Length / Context.SectorSize;
    Interface.ph_bbuf = SectorBuffer;
    Interface.p_user = &Context;
    Device.bdif = &Interface;
    Device.part_size = Context.Length;
    Context.Status = STATUS_SUCCESS;

    if (E4FormatVolume(&Device, Uuid, Utf8Label) != EOK || !NT_SUCCESS(Context.Status)) goto Done;
    Status = NtFlushBuffersFile(Context.Handle, &IoStatus);
    if (!NT_SUCCESS(Status) && Status != STATUS_INVALID_DEVICE_REQUEST && Status != STATUS_NOT_SUPPORTED) goto Done;
    Status = Ext4FsControl(Context.Handle, FSCTL_DISMOUNT_VOLUME);
    if (!NT_SUCCESS(Status)) goto Done;
    Ext4FsControl(Context.Handle, FSCTL_UNLOCK_VOLUME);
    Locked = FALSE;
    NtClose(Context.Handle);
    Context.Handle = NULL;

    Status = NtOpenFile(&Context.Handle, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status)) return FALSE;
    Success = Ext4VolumeHasFileSystem(Context.Handle, L"EXT4");
    if (Success && Callback)
    {
        Percent = 100;
        Callback(PROGRESS, 0, &Percent);
    }

Done:
    if (Locked) Ext4FsControl(Context.Handle, FSCTL_UNLOCK_VOLUME);
    if (Context.Handle) NtClose(Context.Handle);
    return Success;
}
