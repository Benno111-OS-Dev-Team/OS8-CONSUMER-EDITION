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
#define SVGA_REG_CAPABILITIES 17
#define SVGA_REG_MEM_SIZE 19
#define SVGA_REG_CONFIG_DONE 20
#define SVGA_REG_SYNC   21
#define SVGA_REG_BUSY   22
#define SVGA_REG_GMR_MAX_IDS 43
#define SVGA_REG_GMRS_MAX_PAGES 46
#define SVGA_CAP_EXTENDED_FIFO 0x00008000
#define SVGA_CAP_ALPHA_CURSOR  0x00000200
#define SVGA_CAP_GMR2          0x00400000
#define SVGA_FIFO_CAPABILITIES 4
#define SVGA_FIFO_CAP_CURSOR_BYPASS_3 (1U << 4)
#define SVGA_FIFO_CAP_SCREEN_OBJECT (1U << 7)
#define SVGA_FIFO_CAP_GMR2 (1U << 8)
#define SVGA_FIFO_CAP_SCREEN_OBJECT_2 (1U << 9)
#define SVGA_FIFO_CURSOR_ON 9
#define SVGA_FIFO_CURSOR_X 10
#define SVGA_FIFO_CURSOR_Y 11
#define SVGA_FIFO_CURSOR_COUNT 12
#define SVGA_FIFO_CURSOR_SCREEN_ID 15
#define SVGA_CMD_DEFINE_ALPHA_CURSOR 22
#define SVGA_CMD_DEFINE_GMRFB 36
#define SVGA_CMD_BLIT_GMRFB_TO_SCREEN 37
#define SVGA_CMD_DEFINE_GMR2 41
#define SVGA_CMD_REMAP_GMR2 42
#define SVGA_EXT_FIFO_START 4096
#define SVGA_TIMEOUT    2000

/* Wire constants and command layouts: VMware SVGA interface, svga_reg.h.
 * The guest owns GMR 0 only for the lifetime of this provider. */

typedef struct _SVGA_CONTEXT
{
    VDISP_CONTEXT Base;
    PUCHAR Port;
    PULONG Fifo;
    ULONG FifoLength, Limit, Start;
    KMUTEX FifoMutex;
    ULONG OldWidth, OldHeight, OldBpp, OldEnable, OldConfig, OldFifo[4];
    BOOLEAN ModeChanged, FifoEnabled, CursorDefined, DmaDefined, DmaEnabled;
    ULONG CursorGeneration;
    PVOID Dma;
    ULONG DmaBytes, DmaPitch;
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
        if (!SvgaRead(Context, SVGA_REG_BUSY) &&
            (!Context->FifoEnabled ||
             READ_REGISTER_ULONG(Context->Fifo + 2) ==
             READ_REGISTER_ULONG(Context->Fifo + 3)))
            return STATUS_SUCCESS;
        VdispDelay();
    }
    return STATUS_IO_TIMEOUT;
}

/* Serialize complete commands, not individual words: the host must never
 * see a partially published variable-length command. Caller owns FifoMutex. */
static NTSTATUS
SvgaSubmit(SVGA_CONTEXT *Context, const ULONG *Words, ULONG Count)
{
    ULONG Next, Stop, Following, Free, i;
    NTSTATUS Status;

    if (!Context->FifoEnabled || !Count ||
        Count > (Context->Limit - Context->Start - 4) / 4)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    Next = READ_REGISTER_ULONG(Context->Fifo + 2);
    Stop = READ_REGISTER_ULONG(Context->Fifo + 3);
    if (!SvgaFifoAdvanceFrom(Context->Start, Context->Limit, Next, Stop, &Following))
        return STATUS_DEVICE_PROTOCOL_ERROR;
    Free = Stop > Next ? Stop - Next - 4 :
                         Context->Limit - Next + Stop - Context->Start - 4;
    if (Free < Count * 4)
    {
        Status = SvgaSync(Context);
        if (!NT_SUCCESS(Status))
            return Status;
        Stop = READ_REGISTER_ULONG(Context->Fifo + 3);
        if (Stop != Next)
            return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    for (i = 0; i < Count; ++i)
    {
        WRITE_REGISTER_ULONG(Context->Fifo + Next / 4, Words[i]);
        Next += 4;
        if (Next == Context->Limit)
            Next = Context->Start;
    }
    KeMemoryBarrier();
    WRITE_REGISTER_ULONG(Context->Fifo + 2, Next);
    return SvgaSync(Context);
}

static VOID
SvgaPointerRegisters(SVGA_CONTEXT *Context, BOOLEAN Visible, LONG X, LONG Y)
{
    WRITE_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CURSOR_X, (ULONG)X);
    WRITE_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CURSOR_Y, (ULONG)Y);
    WRITE_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CURSOR_ON, Visible ? 1 : 0);
    KeMemoryBarrier();
    WRITE_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CURSOR_COUNT,
                         READ_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CURSOR_COUNT) + 1);
}

static NTSTATUS
SvgaUpdatePointer(PSOFTGPU_DEVICE Device)
{
    SVGA_CONTEXT *Context = Device->PlatformContext;
    ULONG Width = Device->PointerWidth, Height = Device->PointerHeight, y;
    ULONG *Words;
    NTSTATUS Status = STATUS_SUCCESS;

    KeWaitForSingleObject(&Context->FifoMutex, Executive, KernelMode, FALSE, NULL);
    if (Device->PointerShapeValid && Width && Height &&
        Width <= SOFTGPU_POINTER_MAX_WIDTH && Height <= SOFTGPU_POINTER_MAX_HEIGHT &&
        (!Context->CursorDefined || Context->CursorGeneration != Device->PointerShapeGeneration))
    {
        Words = ExAllocatePoolZero(NonPagedPool, (6 + Width * Height) * sizeof(ULONG), VDISP_TAG);
        if (!Words)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        Words[0] = SVGA_CMD_DEFINE_ALPHA_CURSOR;
        Words[1] = 0;
        Words[2] = Device->PointerHotX;
        Words[3] = Device->PointerHotY;
        Words[4] = Width;
        Words[5] = Height;
        for (y = 0; y < Height; ++y)
            RtlCopyMemory(Words + 6 + y * Width,
                          Device->PointerPixels + y * SOFTGPU_POINTER_MAX_WIDTH, Width * 4);
        Status = SvgaSubmit(Context, Words, 6 + Width * Height);
        ExFreePoolWithTag(Words, VDISP_TAG);
        if (!NT_SUCCESS(Status))
            goto Done;
        Context->CursorDefined = TRUE;
        Context->CursorGeneration = Device->PointerShapeGeneration;
    }
    SvgaPointerRegisters(Context, Context->CursorDefined && Device->PointerShapeValid &&
                         Device->PointerVisible, Device->PointerX, Device->PointerY);
Done:
    KeReleaseMutex(&Context->FifoMutex, FALSE);
    return Status;
}

static BOOLEAN
SvgaReleaseDma(SVGA_CONTEXT *Context)
{
    ULONG Destroy[] = {SVGA_CMD_DEFINE_GMR2, 0, 0};

    Context->DmaEnabled = FALSE;
    if (Context->DmaDefined &&
        !NT_SUCCESS(SvgaSubmit(Context, Destroy, RTL_NUMBER_OF(Destroy))))
    {
        /* The host may still reference these pages: never return them to
         * the allocator without an acknowledged GMR destruction. */
        DPRINT1("vmsvga: retaining DMA pages after unacknowledged GMR destruction\n");
        return FALSE;
    }
    Context->DmaDefined = FALSE;
    if (Context->Dma)
    {
        MmFreeContiguousMemorySpecifyCache(Context->Dma, Context->DmaBytes, MmCached);
        Context->Dma = NULL;
    }
    return TRUE;
}

static NTSTATUS
SvgaPresentPrimary(PSOFTGPU_DEVICE Device, const VOID *Source, SIZE_T SourceSize,
                   ULONG Pitch, ULONG Width, ULONG Height)
{
    SVGA_CONTEXT *Context = Device->PlatformContext;
    ULONG y, RowBytes;
    ULONG Words[] = {SVGA_CMD_DEFINE_GMRFB, 0, 0, Context->DmaPitch, 32 | (24 << 8),
                     SVGA_CMD_BLIT_GMRFB_TO_SCREEN, 0, 0, 0, 0, Width, Height, 0};
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    if (!Source || Width != Context->Base.Width || Height != Context->Base.Height)
        return Status;
    RowBytes = Width * 4;
    if (Pitch < RowBytes || (ULONGLONG)(Height - 1) * Pitch + RowBytes > SourceSize)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    KeWaitForSingleObject(&Context->FifoMutex, Executive, KernelMode, FALSE, NULL);
    if (Context->DmaEnabled)
    {
        for (y = 0; y < Height; ++y)
            RtlCopyMemory((PUCHAR)Context->Dma + y * Context->DmaPitch,
                          (const UCHAR *)Source + (SIZE_T)y * Pitch, RowBytes);
        KeMemoryBarrier();
        Status = SvgaSubmit(Context, Words, RTL_NUMBER_OF(Words));
        if (NT_SUCCESS(Status))
            InterlockedExchange(&Context->Base.HardwareFrame, 1);
        else
        {
            /* Do not overwrite possibly in-flight data on the next present. */
            Context->DmaEnabled = FALSE;
            InterlockedExchange(&Context->Base.HardwareFrame, 0);
        }
    }
    KeReleaseMutex(&Context->FifoMutex, FALSE);
    return Status;
}

static BOOLEAN
SvgaInitDma(SVGA_CONTEXT *Context)
{
    ULONG Pages, i, *Words;
    ULONG Define[] = {SVGA_CMD_DEFINE_GMR2, 0, 0};
    PHYSICAL_ADDRESS Low = {0}, High = {0}, Boundary = {0}, Physical;
    NTSTATUS Status;

    Context->DmaPitch = Context->Base.Width * 4;
    Context->DmaBytes = (Context->DmaPitch * Context->Base.Height + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    Pages = Context->DmaBytes / PAGE_SIZE;
    if (!SvgaRead(Context, SVGA_REG_GMR_MAX_IDS) ||
        Pages > SvgaRead(Context, SVGA_REG_GMRS_MAX_PAGES) ||
        Pages + 5 > (Context->Limit - Context->Start - 4) / 4)
        return TRUE; /* Ordinary framebuffer is still supported. */

    High.QuadPart = 0xffffffffULL;
    Context->Dma = MmAllocateContiguousMemorySpecifyCache(Context->DmaBytes,
                   Low, High, Boundary, MmCached);
    if (!Context->Dma)
        return TRUE;
    Physical = MmGetPhysicalAddress(Context->Dma);
    if (Physical.QuadPart < 0 ||
        (ULONGLONG)Physical.QuadPart + Context->DmaBytes > 0x100000000ULL ||
        (Physical.QuadPart & (PAGE_SIZE - 1)))
        return SvgaReleaseDma(Context);

    Words = ExAllocatePoolZero(NonPagedPool, (5 + Pages) * sizeof(ULONG), VDISP_TAG);
    if (!Words)
        return SvgaReleaseDma(Context);
    RtlZeroMemory(Context->Dma, Context->DmaBytes);
    Define[2] = Pages;
    Words[0] = SVGA_CMD_REMAP_GMR2;
    Words[1] = 0;
    Words[2] = 0; /* 32-bit physical page numbers */
    Words[3] = 0;
    Words[4] = Pages;
    for (i = 0; i < Pages; ++i)
        Words[5 + i] = (ULONG)(Physical.QuadPart / PAGE_SIZE) + i;
    Context->DmaDefined = TRUE;
    Status = SvgaSubmit(Context, Define, RTL_NUMBER_OF(Define));
    if (NT_SUCCESS(Status))
        Status = SvgaSubmit(Context, Words, 5 + Pages);
    ExFreePoolWithTag(Words, VDISP_TAG);
    if (!NT_SUCCESS(Status))
        return SvgaReleaseDma(Context);
    Context->DmaEnabled = TRUE;
    Context->Base.PresentPrimary = SvgaPresentPrimary;
    return TRUE;
}

NTSTATUS
VdispRefresh(VDISP_CONTEXT *Base)
{
    SVGA_CONTEXT *Context = CONTAINING_RECORD(Base, SVGA_CONTEXT, Base);
    ULONG Words[] = {SVGA_CMD_UPDATE, 0, 0, Base->Width, Base->Height};
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&Context->FifoMutex, Executive, KernelMode, FALSE, NULL);
    if (!ReadNoFence(&Base->HardwareFrame))
        Status = SvgaSubmit(Context, Words, RTL_NUMBER_OF(Words));
    KeReleaseMutex(&Context->FifoMutex, FALSE);
    return Status;
}

NTSTATUS
VdispClose(VDISP_CONTEXT *Base)
{
    SVGA_CONTEXT *Context = CONTAINING_RECORD(Base, SVGA_CONTEXT, Base);
    ULONG i;

    if (Context->Base.UpdatePointer)
        SvgaPointerRegisters(Context, FALSE, 0, 0);
    SvgaReleaseDma(Context);
    if (Context->ModeChanged)
    {
        SvgaWrite(Context, SVGA_REG_CONFIG_DONE, 0);
        SvgaWrite(Context, SVGA_REG_WIDTH, Context->OldWidth);
        SvgaWrite(Context, SVGA_REG_HEIGHT, Context->OldHeight);
        SvgaWrite(Context, SVGA_REG_BPP, Context->OldBpp);
        SvgaWrite(Context, SVGA_REG_ENABLE, Context->OldEnable);
        if (Context->OldConfig)
        {
            for (i = 0; i < 4; ++i)
                WRITE_REGISTER_ULONG(Context->Fifo + i, Context->OldFifo[i]);
            KeMemoryBarrier();
            SvgaWrite(Context, SVGA_REG_CONFIG_DONE, Context->OldConfig);
        }
    }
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
    ULONG PortLength, FrameLength, FifoLength, Width, Height, Pitch, Offset, Caps, FifoCaps, i, Following;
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

    KeInitializeMutex(&Context->FifoMutex, 0);
    Context->Port = (PUCHAR)(ULONG_PTR)Port.QuadPart;
    SvgaWrite(Context, SVGA_REG_ID, SVGA_ID_2);
    if (SvgaRead(Context, SVGA_REG_ID) != SVGA_ID_2)
        goto Failed;

    Context->OldWidth = Width = SvgaRead(Context, SVGA_REG_WIDTH);
    Context->OldHeight = Height = SvgaRead(Context, SVGA_REG_HEIGHT);
    Context->OldBpp = SvgaRead(Context, SVGA_REG_BPP);
    Context->OldEnable = SvgaRead(Context, SVGA_REG_ENABLE);
    Context->OldConfig = SvgaRead(Context, SVGA_REG_CONFIG_DONE);
    Caps = SvgaRead(Context, SVGA_REG_CAPABILITIES);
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

    if (Context->OldConfig)
    {
        /* Drain the existing firmware FIFO before replacing its ring. */
        for (i = 0; i < 4; ++i)
            Context->OldFifo[i] = READ_REGISTER_ULONG(Context->Fifo + i);
        if (Context->OldFifo[1] > min(FifoLength, SvgaRead(Context, SVGA_REG_MEM_SIZE)) ||
            !SvgaFifoAdvanceFrom(Context->OldFifo[0], Context->OldFifo[1],
                                 Context->OldFifo[2], Context->OldFifo[3], &Following))
            goto Failed;
        Context->FifoEnabled = TRUE;
        Status = SvgaSync(Context);
        Context->FifoEnabled = FALSE;
        if (!NT_SUCCESS(Status))
            goto Failed;
        Context->OldFifo[3] = Context->OldFifo[2];
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Context->ModeChanged = TRUE;
    SvgaWrite(Context, SVGA_REG_CONFIG_DONE, 0);
    SvgaWrite(Context, SVGA_REG_WIDTH, Width);
    SvgaWrite(Context, SVGA_REG_HEIGHT, Height);
    SvgaWrite(Context, SVGA_REG_BPP, 32);
    SvgaWrite(Context, SVGA_REG_ENABLE, 1);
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

    Context->Start = SVGA_FIFO_START;
    if ((Caps & SVGA_CAP_EXTENDED_FIFO) &&
        Context->Limit >= SVGA_EXT_FIFO_START + (6 + SOFTGPU_POINTER_PIXEL_COUNT) * 4 + 8)
        Context->Start = SVGA_EXT_FIFO_START;
    WRITE_REGISTER_ULONG(Context->Fifo, Context->Start);
    WRITE_REGISTER_ULONG(Context->Fifo + 1, Context->Limit);
    WRITE_REGISTER_ULONG(Context->Fifo + 2, Context->Start);
    WRITE_REGISTER_ULONG(Context->Fifo + 3, Context->Start);
    KeMemoryBarrier();
    SvgaWrite(Context, SVGA_REG_CONFIG_DONE, 1);
    Context->FifoEnabled = TRUE;

    Context->Base.Width = Width;
    Context->Base.Height = Height;
    Context->Base.Pitch = Pitch;
    if (Context->Start == SVGA_EXT_FIFO_START)
    {
        FifoCaps = READ_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CAPABILITIES);
        if ((Caps & SVGA_CAP_ALPHA_CURSOR) &&
            (FifoCaps & SVGA_FIFO_CAP_CURSOR_BYPASS_3))
        {
            if (FifoCaps & (SVGA_FIFO_CAP_SCREEN_OBJECT | SVGA_FIFO_CAP_SCREEN_OBJECT_2))
                WRITE_REGISTER_ULONG(Context->Fifo + SVGA_FIFO_CURSOR_SCREEN_ID, 0);
            SvgaPointerRegisters(Context, FALSE, 0, 0);
            Context->Base.UpdatePointer = SvgaUpdatePointer;
            if ((Caps & SVGA_CAP_GMR2) && (FifoCaps & SVGA_FIFO_CAP_GMR2) &&
                (FifoCaps & (SVGA_FIFO_CAP_SCREEN_OBJECT | SVGA_FIFO_CAP_SCREEN_OBJECT_2)) &&
                !SvgaInitDma(Context))
            {
                Status = STATUS_DEVICE_PROTOCOL_ERROR;
                goto Failed;
            }
        }
    }
    Status = VdispRefresh(&Context->Base);
    if (!NT_SUCCESS(Status))
        goto Failed;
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
