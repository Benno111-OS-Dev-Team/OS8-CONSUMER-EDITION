/*
 * PROJECT:     LiberNT VMware display miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SVGA II PCI framebuffer and FIFO scanout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "virtualdisplay.h"
#include "svga_fifo.h"

#define SVGA_ID_2       0x90000002UL
#define SVGA_REG_ID     0
#define SVGA_REG_ENABLE 1
#define SVGA_REG_WIDTH  2
#define SVGA_REG_HEIGHT 3
#define SVGA_REG_MAX_WIDTH 4
#define SVGA_REG_MAX_HEIGHT 5
#define SVGA_REG_BPP    7
#define SVGA_REG_RED    9
#define SVGA_REG_GREEN  10
#define SVGA_REG_BLUE   11
#define SVGA_REG_PITCH  12
#define SVGA_REG_FB_OFFSET 14
#define SVGA_REG_VRAM_SIZE 15
#define SVGA_REG_MEM_SIZE 19
#define SVGA_REG_CONFIG_DONE 20
#define SVGA_REG_SYNC   21
#define SVGA_REG_BUSY   22
#define SVGA_TIMEOUT    2000

typedef struct _SVGA_CONTEXT
{
    VDISP_CONTEXT Base;
    PUCHAR Port;
    PULONG Fifo;
    ULONG FifoLength, Limit;
    BOOLEAN Enabled, FifoEnabled;
} SVGA_CONTEXT;

static VOID
SvgaWrite(SVGA_CONTEXT *Context, ULONG Register, ULONG Value)
{
    WRITE_PORT_ULONG((PULONG)Context->Port, Register);
    WRITE_PORT_ULONG((PULONG)(Context->Port + 1), Value);
}

static ULONG
SvgaRead(SVGA_CONTEXT *Context, ULONG Register)
{
    WRITE_PORT_ULONG((PULONG)Context->Port, Register);
    return READ_PORT_ULONG((PULONG)(Context->Port + 1));
}

static NTSTATUS
SvgaSync(SVGA_CONTEXT *Context)
{
    ULONG i;

    SvgaWrite(Context, SVGA_REG_SYNC, 1);
    for (i = 0; i < SVGA_TIMEOUT; ++i)
    {
        if (!SvgaRead(Context, SVGA_REG_BUSY))
            return STATUS_SUCCESS;
        VdispDelay();
    }
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS
SvgaPush(SVGA_CONTEXT *Context, ULONG Word)
{
    ULONG Next, Stop, Following;
    NTSTATUS Status;

    Next = READ_REGISTER_ULONG(Context->Fifo + 2);
    Stop = READ_REGISTER_ULONG(Context->Fifo + 3);
    if (!SvgaFifoAdvance(Context->Limit, Next, Stop, &Following))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    if (Following == Stop)
    {
        Status = SvgaSync(Context);
        if (!NT_SUCCESS(Status))
            return Status;
        Stop = READ_REGISTER_ULONG(Context->Fifo + 3);
        if (!SvgaFifoAdvance(Context->Limit, Next, Stop, &Following) ||
            Following == Stop)
            return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    WRITE_REGISTER_ULONG(Context->Fifo + Next / sizeof(ULONG), Word);
    KeMemoryBarrier();
    WRITE_REGISTER_ULONG(Context->Fifo + 2, Following);
    return STATUS_SUCCESS;
}

NTSTATUS
VdispRefresh(VDISP_CONTEXT *Base)
{
    SVGA_CONTEXT *Context = CONTAINING_RECORD(Base, SVGA_CONTEXT, Base);
    ULONG Words[] = {SVGA_CMD_UPDATE, 0, 0, Base->Width, Base->Height};
    ULONG i;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeMemoryBarrier();
    for (i = 0; i < RTL_NUMBER_OF(Words); ++i)
    {
        Status = SvgaPush(Context, Words[i]);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return SvgaSync(Context);
}

NTSTATUS
VdispClose(VDISP_CONTEXT *Base)
{
    SVGA_CONTEXT *Context = CONTAINING_RECORD(Base, SVGA_CONTEXT, Base);

    if (Context->FifoEnabled)
        SvgaWrite(Context, SVGA_REG_CONFIG_DONE, 0);
    if (Context->Enabled)
        SvgaWrite(Context, SVGA_REG_ENABLE, 0);
    if (Context->Fifo)
        MmUnmapIoSpace(Context->Fifo, Context->FifoLength);
    ExFreePoolWithTag(Context, VDISP_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS
VdispOpen(PDXGK_INTERFACE Interface, PSOFTGPU_PLATFORM_CONFIG Config,
          VDISP_CONTEXT **Opened)
{
    UCHAR Pci[256];
    PHYSICAL_ADDRESS Port, Frame, Fifo;
    ULONG PortLength, FrameLength, FifoLength, Width, Height, Pitch, Offset;
    ULONGLONG Visible;
    SVGA_CONTEXT *Context;
    NTSTATUS Status = STATUS_DEVICE_CONFIGURATION_ERROR;

    *Opened = NULL;
    if (!VdispReadPci(Interface, Pci) ||
        Pci[0] != 0xAD || Pci[1] != 0x15 || Pci[2] != 0x05 || Pci[3] != 4 ||
        (Pci[4] & 3) != 3 ||
        !VdispBar(Interface, Pci, 0, TRUE, &Port, &PortLength) || PortLength < 8 ||
        !VdispBar(Interface, Pci, 1, FALSE, &Frame, &FrameLength) ||
        !VdispBar(Interface, Pci, 2, FALSE, &Fifo, &FifoLength))
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Context = ExAllocatePoolZero(NonPagedPool, sizeof(*Context), VDISP_TAG);
    if (!Context)
        return STATUS_INSUFFICIENT_RESOURCES;

    Context->Port = (PUCHAR)(ULONG_PTR)Port.QuadPart;
    SvgaWrite(Context, SVGA_REG_ID, SVGA_ID_2);
    if (SvgaRead(Context, SVGA_REG_ID) != SVGA_ID_2)
        goto Failed;

    Width = SvgaRead(Context, SVGA_REG_WIDTH);
    Height = SvgaRead(Context, SVGA_REG_HEIGHT);
    if (Width < 640 || Height < 480 || Width > 1920 || Height > 1200)
    {
        Width = 1024;
        Height = 768;
    }
    Width = min(Width, SvgaRead(Context, SVGA_REG_MAX_WIDTH));
    Height = min(Height, SvgaRead(Context, SVGA_REG_MAX_HEIGHT));
    if (Width < 640 || Height < 480)
        goto Failed;

    Context->FifoLength = min(FifoLength, SvgaRead(Context, SVGA_REG_MEM_SIZE));
    Context->Limit = min(Context->FifoLength & ~3UL, 64 * 1024UL);
    if (Context->Limit < SVGA_FIFO_START + 10 * 1024)
        goto Failed;
    Context->FifoLength = Context->Limit;
    Context->Fifo = MmMapIoSpace(Fifo, Context->FifoLength, MmNonCached);
    if (!Context->Fifo)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Failed;
    }

    SvgaWrite(Context, SVGA_REG_CONFIG_DONE, 0);
    SvgaWrite(Context, SVGA_REG_WIDTH, Width);
    SvgaWrite(Context, SVGA_REG_HEIGHT, Height);
    SvgaWrite(Context, SVGA_REG_BPP, 32);
    SvgaWrite(Context, SVGA_REG_ENABLE, 1);
    Context->Enabled = TRUE;
    if (SvgaRead(Context, SVGA_REG_WIDTH) != Width ||
        SvgaRead(Context, SVGA_REG_HEIGHT) != Height ||
        SvgaRead(Context, SVGA_REG_BPP) != 32 ||
        SvgaRead(Context, SVGA_REG_RED) != 0x00FF0000 ||
        SvgaRead(Context, SVGA_REG_GREEN) != 0x0000FF00 ||
        SvgaRead(Context, SVGA_REG_BLUE) != 0x000000FF)
        goto Failed;

    Pitch = SvgaRead(Context, SVGA_REG_PITCH);
    Offset = SvgaRead(Context, SVGA_REG_FB_OFFSET);
    FrameLength = min(FrameLength, SvgaRead(Context, SVGA_REG_VRAM_SIZE));
    Visible = (ULONGLONG)Pitch * Height;
    if (Pitch < Width * 4 || Pitch > SOFTGPU_MAX_DISPLAY_PITCH ||
        Offset >= FrameLength || Visible > FrameLength - Offset)
        goto Failed;

    WRITE_REGISTER_ULONG(Context->Fifo, SVGA_FIFO_START);
    WRITE_REGISTER_ULONG(Context->Fifo + 1, Context->Limit);
    WRITE_REGISTER_ULONG(Context->Fifo + 2, SVGA_FIFO_START);
    WRITE_REGISTER_ULONG(Context->Fifo + 3, SVGA_FIFO_START);
    KeMemoryBarrier();
    SvgaWrite(Context, SVGA_REG_CONFIG_DONE, 1);
    Context->FifoEnabled = TRUE;

    Context->Base.Width = Width;
    Context->Base.Height = Height;
    Context->Base.Pitch = Pitch;
    Config->Width = Width;
    Config->Height = Height;
    Config->Format = D3DDDIFMT_X8R8G8B8;
    Config->ScanoutPitch = Pitch;
    Config->ScanoutPhysicalAddress.QuadPart = Frame.QuadPart + Offset;
    Config->ScanoutSize = Visible;
    *Opened = &Context->Base;
    return STATUS_SUCCESS;

Failed:
    VdispClose(&Context->Base);
    return Status;
}
