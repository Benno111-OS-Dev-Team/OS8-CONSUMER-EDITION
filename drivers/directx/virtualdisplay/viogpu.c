/*
 * PROJECT:     LiberNT VirtIO graphics miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VirtIO 1.2 PCI split-ring 2D scanout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "virtualdisplay.h"
#include "viogpu_protocol.h"

#define VG_COMMON_LENGTH 56
#define VG_STATUS        20
#define VG_QUEUE_SELECT  22
#define VG_QUEUE_PAGES   PAGE_SIZE
#define VG_AVAIL_OFFSET  128
#define VG_USED_OFFSET   256
#define VG_REQUEST_OFFSET 512
#define VG_RESPONSE_OFFSET 1024
#define VG_TIMEOUT       2000

C_ASSERT(sizeof(VG_HEADER) == 24);
C_ASSERT(sizeof(VG_DISPLAY_INFO) == 408);
C_ASSERT(sizeof(VG_CREATE) == 40);
C_ASSERT(sizeof(VG_ATTACH_BACKING) == 48);
C_ASSERT(sizeof(VG_SCANOUT) == 48);
C_ASSERT(sizeof(VG_TRANSFER_REQUEST) == 56);
C_ASSERT(sizeof(VG_FLUSH_REQUEST) == 48);
C_ASSERT(sizeof(VG_DESCRIPTOR) == 16);
C_ASSERT(sizeof(VG_AVAIL) <= VG_USED_OFFSET - VG_AVAIL_OFFSET);
C_ASSERT(sizeof(VG_USED) <= VG_REQUEST_OFFSET - VG_USED_OFFSET);
C_ASSERT(VG_RESPONSE_OFFSET + sizeof(VG_DISPLAY_INFO) <= PAGE_SIZE);

typedef struct _VG_CONTEXT
{
    VDISP_CONTEXT Base;
    PUCHAR Common, Notify, Queue, Frame;
    ULONG CommonLength, NotifyLength, NotifyOffset, FrameBytes;
    USHORT Submitted, Completed;
    ULONGLONG Fence;
    BOOLEAN BusActive, Failed;
} VG_CONTEXT;

static ULONG
VgLe32(const UCHAR *Bytes)
{
    return (ULONG)Bytes[0] | ((ULONG)Bytes[1] << 8) |
           ((ULONG)Bytes[2] << 16) | ((ULONG)Bytes[3] << 24);
}

static PUCHAR
VgFindCapability(PDXGK_INTERFACE Interface, const UCHAR *Pci,
                 UCHAR Type, ULONG Minimum, PULONG Length, PULONG Multiplier)
{
    PHYSICAL_ADDRESS Address;
    ULONG Cap, Count, Offset, BarLength, Size;
    const UCHAR *Entry;

    if (!(Pci[6] & 0x10))
        return NULL;
    Cap = Pci[0x34] & 0xFC;
    for (Count = 0; Count < 48 && Cap >= 0x40 && Cap <= 0xF0; ++Count)
    {
        Entry = Pci + Cap;
        if (Entry[0] == 9 && Entry[3] == Type && Entry[2] >= (Multiplier ? 20 : 16) &&
            (ULONG)Entry[2] <= 256 - Cap)
        {
            Offset = VgLe32(Entry + 8);
            Size = VgLe32(Entry + 12);
            if (!VdispBar(Interface, Pci, Entry[4], FALSE, &Address, &BarLength) ||
                !VgCapabilityRange(BarLength, Offset, Size, Minimum) ||
                (Offset & (Type == 1 ? 3 : 1)))
                return NULL;
            if (Multiplier)
                *Multiplier = VgLe32(Entry + 16);
            Address.QuadPart += Offset;
            *Length = Size;
            return MmMapIoSpace(Address, Size, MmNonCached);
        }
        Cap = Entry[1] & 0xFC;
    }
    return NULL;
}

static VOID
VgWrite32(VG_CONTEXT *Context, ULONG Offset, ULONG Value)
{
    WRITE_REGISTER_ULONG((PULONG)(Context->Common + Offset), Value);
}

static VOID
VgWrite16(VG_CONTEXT *Context, ULONG Offset, USHORT Value)
{
    WRITE_REGISTER_USHORT((PUSHORT)(Context->Common + Offset), Value);
}

static USHORT
VgRead16(VG_CONTEXT *Context, ULONG Offset)
{
    return READ_REGISTER_USHORT((PUSHORT)(Context->Common + Offset));
}

static VOID
VgWrite64(VG_CONTEXT *Context, ULONG Offset, ULONGLONG Value)
{
    VgWrite32(Context, Offset, (ULONG)Value);
    VgWrite32(Context, Offset + 4, (ULONG)(Value >> 32));
}

static BOOLEAN
VgReset(VG_CONTEXT *Context)
{
    ULONG i;

    WRITE_REGISTER_UCHAR(Context->Common + VG_STATUS, 0);
    for (i = 0; i < VG_TIMEOUT; ++i)
    {
        if (!READ_REGISTER_UCHAR(Context->Common + VG_STATUS))
            return TRUE;
        VdispDelay();
    }
    return FALSE;
}

static PVOID
VgAllocate(ULONG Size)
{
    PHYSICAL_ADDRESS Low, High, Boundary;
    Low.QuadPart = Boundary.QuadPart = 0;
    High.QuadPart = MAXLONGLONG;
    return MmAllocateContiguousMemorySpecifyCache(Size, Low, High, Boundary, MmNonCached);
}

static NTSTATUS
VgInitialize(VG_CONTEXT *Context, ULONG Multiplier)
{
    ULONGLONG Address;
    VG_AVAIL *Available;

    if (!VgReset(Context))
        return STATUS_IO_TIMEOUT;
    Context->BusActive = TRUE;
    WRITE_REGISTER_UCHAR(Context->Common + VG_STATUS, 3);

    VgWrite32(Context, 0, 1);
    if (!(READ_REGISTER_ULONG((PULONG)(Context->Common + 4)) & 1))
        return STATUS_NOT_SUPPORTED;
    VgWrite32(Context, 8, 0);
    VgWrite32(Context, 12, 0);
    VgWrite32(Context, 8, 1);
    VgWrite32(Context, 12, 1);
    WRITE_REGISTER_UCHAR(Context->Common + VG_STATUS, 11);
    if (!(READ_REGISTER_UCHAR(Context->Common + VG_STATUS) & 8))
        return STATUS_NOT_SUPPORTED;

    Context->Queue = VgAllocate(VG_QUEUE_PAGES);
    if (!Context->Queue)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Context->Queue, VG_QUEUE_PAGES);
    Address = MmGetPhysicalAddress(Context->Queue).QuadPart;
    Available = (VG_AVAIL *)(Context->Queue + VG_AVAIL_OFFSET);
    Available->Flags = 1;

    VgWrite16(Context, VG_QUEUE_SELECT, 0);
    if (VgRead16(Context, 24) < VG_QUEUE_SIZE || VgRead16(Context, 28))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!VgNotifyRange(Context->NotifyLength, Multiplier, VgRead16(Context, 30),
                       &Context->NotifyOffset))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    VgWrite16(Context, 24, VG_QUEUE_SIZE);
    VgWrite16(Context, 26, 0xFFFF);
    VgWrite64(Context, 32, Address);
    VgWrite64(Context, 40, Address + VG_AVAIL_OFFSET);
    VgWrite64(Context, 48, Address + VG_USED_OFFSET);
    KeMemoryBarrier();
    VgWrite16(Context, 28, 1);
    WRITE_REGISTER_UCHAR(Context->Common + VG_STATUS, 15);
    return STATUS_SUCCESS;
}

static NTSTATUS
VgCommand(VG_CONTEXT *Context, VG_HEADER *Request, ULONG Size,
          ULONG ResponseType, PVOID Response, ULONG ResponseLength)
{
    VG_DESCRIPTOR *Descriptors;
    VG_AVAIL *Available;
    VG_USED *Used;
    VG_HEADER *Reply;
    ULONG i, UsedLength, UsedSlot;
    ULONGLONG Physical;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Size >= sizeof(*Request) && Size <= VG_RESPONSE_OFFSET - VG_REQUEST_OFFSET);
    ASSERT(ResponseLength >= sizeof(VG_HEADER) && ResponseLength <= PAGE_SIZE - VG_RESPONSE_OFFSET);
    if (Context->Failed)
        return STATUS_DEVICE_NOT_READY;

    Descriptors = (VG_DESCRIPTOR *)Context->Queue;
    Available = (VG_AVAIL *)(Context->Queue + VG_AVAIL_OFFSET);
    Used = (VG_USED *)(Context->Queue + VG_USED_OFFSET);
    Reply = (VG_HEADER *)(Context->Queue + VG_RESPONSE_OFFSET);
    Physical = MmGetPhysicalAddress(Context->Queue).QuadPart;

    Request->Flags = VG_FENCE;
    Request->Fence = ++Context->Fence;
    RtlCopyMemory(Context->Queue + VG_REQUEST_OFFSET, Request, Size);
    RtlZeroMemory(Reply, ResponseLength);
    Descriptors[0].Address = Physical + VG_REQUEST_OFFSET;
    Descriptors[0].Length = Size;
    Descriptors[0].Flags = VG_DESC_NEXT;
    Descriptors[0].Next = 1;
    Descriptors[1].Address = Physical + VG_RESPONSE_OFFSET;
    Descriptors[1].Length = ResponseLength;
    Descriptors[1].Flags = VG_DESC_WRITE;
    Descriptors[1].Next = 0;
    Available->Ring[Context->Submitted % VG_QUEUE_SIZE] = 0;
    KeMemoryBarrier();
    Available->Index = ++Context->Submitted;
    KeMemoryBarrier();
    WRITE_REGISTER_USHORT((PUSHORT)(Context->Notify + Context->NotifyOffset), 0);

    for (i = 0; i < VG_TIMEOUT; ++i)
    {
        if (Used->Index != Context->Completed)
            break;
        VdispDelay();
    }
    if (i == VG_TIMEOUT)
    {
        Context->Failed = TRUE;
        return STATUS_IO_TIMEOUT;
    }
    KeMemoryBarrier();
    UsedSlot = Context->Completed % VG_QUEUE_SIZE;
    ++Context->Completed;
    UsedLength = Used->Ring[UsedSlot].Length;
    if (Used->Index != Context->Completed || Used->Ring[UsedSlot].Id ||
        UsedLength < sizeof(VG_HEADER) || UsedLength > ResponseLength ||
        !(Reply->Flags & VG_FENCE) || Reply->Fence != Request->Fence)
    {
        Context->Failed = TRUE;
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    if (Reply->Type != ResponseType || UsedLength != ResponseLength)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    if (Response)
        RtlCopyMemory(Response, Reply, UsedLength);
    return STATUS_SUCCESS;
}

static NTSTATUS
VgNoData(VG_CONTEXT *Context, VG_HEADER *Request, ULONG Size)
{
    return VgCommand(Context, Request, Size, VG_OK, NULL, sizeof(VG_HEADER));
}

NTSTATUS
VdispRefresh(VDISP_CONTEXT *Base)
{
    VG_CONTEXT *Context = CONTAINING_RECORD(Base, VG_CONTEXT, Base);
    VG_TRANSFER_REQUEST Transfer = {0};
    VG_FLUSH_REQUEST Flush = {0};
    NTSTATUS Status;

    Transfer.Header.Type = VG_TRANSFER;
    Transfer.Rect.Width = Base->Width;
    Transfer.Rect.Height = Base->Height;
    Transfer.Resource = VG_RESOURCE;
    KeMemoryBarrier();
    Status = VgNoData(Context, &Transfer.Header, sizeof(Transfer));
    if (!NT_SUCCESS(Status))
        return Status;

    Flush.Header.Type = VG_FLUSH;
    Flush.Rect = Transfer.Rect;
    Flush.Resource = VG_RESOURCE;
    return VgNoData(Context, &Flush.Header, sizeof(Flush));
}

NTSTATUS
VdispClose(VDISP_CONTEXT *Base)
{
    VG_CONTEXT *Context = CONTAINING_RECORD(Base, VG_CONTEXT, Base);
    BOOLEAN Reset = !Context->BusActive || VgReset(Context);

    if (Context->Common)
        MmUnmapIoSpace(Context->Common, Context->CommonLength);
    if (Context->Notify)
        MmUnmapIoSpace(Context->Notify, Context->NotifyLength);
    if (Reset)
    {
        if (Context->Queue)
            MmFreeContiguousMemorySpecifyCache(Context->Queue, VG_QUEUE_PAGES, MmNonCached);
        if (Context->Frame)
            MmFreeContiguousMemorySpecifyCache(Context->Frame, Context->FrameBytes, MmNonCached);
    }
    else
    {
        DPRINT1("VIOGPU: reset not acknowledged, retaining DMA backing\n");
    }
    ExFreePoolWithTag(Context, VDISP_TAG);
    return Reset ? STATUS_SUCCESS : STATUS_IO_TIMEOUT;
}

NTSTATUS
VdispOpen(PDXGK_INTERFACE Interface, PSOFTGPU_PLATFORM_CONFIG Config,
          VDISP_CONTEXT **Opened)
{
    UCHAR Pci[256];
    VG_CONTEXT *Context;
    VG_HEADER Query = {0};
    VG_DISPLAY_INFO Info;
    VG_CREATE Create = {0};
    VG_ATTACH_BACKING Attach = {0};
    VG_SCANOUT Scanout = {0};
    ULONG Multiplier = 0, Width = 1024, Height = 768;
    NTSTATUS Status = STATUS_DEVICE_CONFIGURATION_ERROR;

    *Opened = NULL;
    if (!VdispReadPci(Interface, Pci) ||
        Pci[0] != 0xF4 || Pci[1] != 0x1A || Pci[2] != 0x50 || Pci[3] != 0x10 ||
        (Pci[4] & 6) != 6)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Context = ExAllocatePoolZero(NonPagedPool, sizeof(*Context), VDISP_TAG);
    if (!Context)
        return STATUS_INSUFFICIENT_RESOURCES;
    Context->Common = VgFindCapability(Interface, Pci, 1, VG_COMMON_LENGTH,
                                       &Context->CommonLength, NULL);
    Context->Notify = VgFindCapability(Interface, Pci, 2, 2,
                                       &Context->NotifyLength, &Multiplier);
    if (!Context->Common || !Context->Notify)
        goto Failed;
    Status = VgInitialize(Context, Multiplier);
    if (!NT_SUCCESS(Status))
        goto Failed;
    Query.Type = VG_GET_DISPLAY_INFO;
    Status = VgCommand(Context, &Query, sizeof(Query), VG_OK_DISPLAY_INFO,
                       &Info, sizeof(Info));
    if (!NT_SUCCESS(Status))
        goto Failed;
    if (Info.Displays[0].Enabled &&
        VgDisplaySize(Info.Displays[0].Rect.Width, Info.Displays[0].Rect.Height,
                      &Context->FrameBytes))
    {
        Width = Info.Displays[0].Rect.Width;
        Height = Info.Displays[0].Rect.Height;
    }
    if (!VgDisplaySize(Width, Height, &Context->FrameBytes))
        goto Failed;
    Context->Frame = VgAllocate(Context->FrameBytes);
    if (!Context->Frame)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Failed;
    }
    RtlZeroMemory(Context->Frame, Context->FrameBytes);
    Context->Base.Width = Width;
    Context->Base.Height = Height;
    Context->Base.Pitch = Width * 4;

    Create.Header.Type = VG_CREATE_2D;
    Create.Resource = VG_RESOURCE;
    Create.Format = VG_FORMAT_BGRX;
    Create.Width = Width;
    Create.Height = Height;
    Status = VgNoData(Context, &Create.Header, sizeof(Create));
    if (!NT_SUCCESS(Status))
        goto Failed;
    Attach.Header.Type = VG_ATTACH;
    Attach.Resource = VG_RESOURCE;
    Attach.Count = 1;
    Attach.Address = MmGetPhysicalAddress(Context->Frame).QuadPart;
    Attach.Length = Context->FrameBytes;
    Status = VgNoData(Context, &Attach.Header, sizeof(Attach));
    if (!NT_SUCCESS(Status))
        goto Failed;

    Scanout.Header.Type = VG_SET_SCANOUT;
    Scanout.Rect.Width = Width;
    Scanout.Rect.Height = Height;
    Scanout.Resource = VG_RESOURCE;
    Status = VgNoData(Context, &Scanout.Header, sizeof(Scanout));
    if (!NT_SUCCESS(Status))
        goto Failed;
    Status = VdispRefresh(&Context->Base);
    if (!NT_SUCCESS(Status))
        goto Failed;
    Config->Width = Width;
    Config->Height = Height;
    Config->Format = D3DDDIFMT_X8R8G8B8;
    Config->ScanoutPitch = Context->Base.Pitch;
    Config->ScanoutPhysicalAddress.QuadPart = Attach.Address;
    Config->ScanoutSize = Context->FrameBytes;
    Config->ScanoutShadow = Context->Frame;
    *Opened = &Context->Base;
    return STATUS_SUCCESS;

Failed:
    VdispClose(&Context->Base);
    return NT_SUCCESS(Status) ? STATUS_DEVICE_CONFIGURATION_ERROR : Status;
}
