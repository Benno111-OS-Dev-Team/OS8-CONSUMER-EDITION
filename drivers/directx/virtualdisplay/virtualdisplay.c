/*
 * PROJECT:     LiberNT virtual display miniports
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared asynchronous scanout notification and PCI resource checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "virtualdisplay.h"

BOOLEAN
VdispReadPci(PDXGK_INTERFACE Interface, PUCHAR Config)
{
    ULONG Read = 0;
    return Interface->DxgkCbReadDeviceSpace &&
        NT_SUCCESS(Interface->DxgkCbReadDeviceSpace(Interface->DeviceHandle,
            DXGK_WHICHSPACE_CONFIG, Config, 0, 256, &Read)) && Read == 256;
}

static ULONG
VdispReadLe32(const UCHAR *Bytes)
{
    return (ULONG)Bytes[0] | ((ULONG)Bytes[1] << 8) |
           ((ULONG)Bytes[2] << 16) | ((ULONG)Bytes[3] << 24);
}

BOOLEAN
VdispBar(PDXGK_INTERFACE Interface, const UCHAR *Config, ULONG Bar,
         BOOLEAN Port, PHYSICAL_ADDRESS *Address, PULONG Length)
{
    DXGK_DEVICE_INFO Info;
    PCM_FULL_RESOURCE_DESCRIPTOR Full;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONG Low, i, j;
    ULONGLONG Base, ResourceBase;
    ULONG ResourceLength;

    if (Bar >= 6)
        return FALSE;
    Low = VdispReadLe32(Config + 16 + Bar * 4);
    if (((Low & 1) != 0) != (Port != FALSE))
        return FALSE;
    Base = Low & (Port ? 0xFFFFFFFCUL : 0xFFFFFFF0UL);
    if (!Port && (Low & 6) == 4)
    {
        if (Bar == 5)
            return FALSE;
        Base |= (ULONGLONG)VdispReadLe32(Config + 20 + Bar * 4) << 32;
    }
    if (!Base)
        return FALSE;

    RtlZeroMemory(&Info, sizeof(Info));
    if (!Interface->DxgkCbGetDeviceInformation ||
        !NT_SUCCESS(Interface->DxgkCbGetDeviceInformation(Interface->DeviceHandle, &Info)) ||
        !Info.TranslatedResourceList)
        return FALSE;

    Full = Info.TranslatedResourceList->List;
    for (i = 0; i < Info.TranslatedResourceList->Count; ++i)
    {
        for (j = 0; j < Full->PartialResourceList.Count; ++j)
        {
            Descriptor = &Full->PartialResourceList.PartialDescriptors[j];
            if (Port && Descriptor->Type == CmResourceTypePort &&
                (Descriptor->Flags & CM_RESOURCE_PORT_IO))
            {
                ResourceBase = Descriptor->u.Port.Start.QuadPart;
                ResourceLength = Descriptor->u.Port.Length;
            }
            else if (!Port && Descriptor->Type == CmResourceTypeMemory)
            {
                ResourceBase = Descriptor->u.Memory.Start.QuadPart;
                ResourceLength = Descriptor->u.Memory.Length;
            }
            else
                continue;
            if (ResourceBase == Base && ResourceLength)
            {
                Address->QuadPart = Base;
                *Length = ResourceLength;
                return TRUE;
            }
        }
        Full = (PCM_FULL_RESOURCE_DESCRIPTOR)&Full->PartialResourceList.PartialDescriptors[j];
    }
    return FALSE;
}

VOID
VdispDelay(VOID)
{
    LARGE_INTEGER Interval;
    Interval.QuadPart = -10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

static VOID NTAPI
VdispWorker(PVOID Parameter)
{
    VDISP_CONTEXT *Context = Parameter;
    NTSTATUS Status;

    for (;;)
    {
        KeWaitForSingleObject(&Context->Wake, Executive, KernelMode, FALSE, NULL);
        if (ReadNoFence(&Context->Stop))
            break;
        Status = VdispRefresh(Context);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("VDISP: scanout notification failed: 0x%08lx\n", Status);
            break;
        }
    }
    KeSetEvent(&Context->Done, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
SoftGpuPlatformValidatePdo(PDEVICE_OBJECT Pdo)
{
    return Pdo ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
SoftGpuPlatformQueryStart(PSOFTGPU_DEVICE Device, PDXGK_INTERFACE Interface,
                          PSOFTGPU_PLATFORM_CONFIG Config)
{
    VDISP_CONTEXT *Context = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    if (!Device || !Interface || !Config || Device->PlatformContext)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Config, sizeof(*Config));
    Status = VdispOpen(Interface, Config, &Context);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Context != NULL);
    ASSERT(Context->Width && Context->Height && Context->Pitch);
    KeInitializeEvent(&Context->Wake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Context->Done, NotificationEvent, FALSE);
    Device->PlatformContext = Context;
    Device->PlatformPresentPrimary = Context->PresentPrimary;
    Device->PlatformHardwarePointer = Context->UpdatePointer != NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuPlatformStartScanout(PSOFTGPU_DEVICE Device)
{
    VDISP_CONTEXT *Context = Device->PlatformContext;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Thread;
    NTSTATUS Status;

    PAGED_CODE();
    if (!Context || Context->Running)
        return STATUS_INVALID_DEVICE_STATE;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&Thread, 0, &Attributes, NULL, NULL,
                                 VdispWorker, Context);
    if (!NT_SUCCESS(Status))
        return Status;
    Context->Running = TRUE;
    ZwClose(Thread);
    KeSetEvent(&Context->Wake, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuPlatformStopScanout(PSOFTGPU_DEVICE Device)
{
    VDISP_CONTEXT *Context;

    PAGED_CODE();
    if (!Device || !Device->PlatformContext)
        return STATUS_SUCCESS;
    Context = Device->PlatformContext;
    if (Context->Running)
    {
        InterlockedExchange(&Context->Stop, 1);
        KeSetEvent(&Context->Wake, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(&Context->Done, Executive, KernelMode, FALSE, NULL);
    }
    Device->PlatformContext = NULL;
    Device->PlatformPresentPrimary = NULL;
    Device->PlatformHardwarePointer = FALSE;
    return VdispClose(Context);
}

VOID
SoftGpuPlatformScanoutWritten(PSOFTGPU_DEVICE Device, const RECT *Rect)
{
    VDISP_CONTEXT *Context;

    if (!Device || !Rect || Rect->left >= Rect->right || Rect->top >= Rect->bottom)
        return;
    Context = Device->PlatformContext;
    if (Context && !ReadNoFence(&Context->Stop))
    {
        InterlockedExchange(&Context->HardwareFrame, 0);
        KeSetEvent(&Context->Wake, IO_NO_INCREMENT, FALSE);
    }
}

ULONG
SoftGpuPlatformDmaBufferPrivateDataSize(VOID)
{
    return 0;
}

ULONG
SoftGpuPlatformDmaBufferSegmentSet(VOID)
{
    return 0;
}


NTSTATUS
SoftGpuPlatformSetPrimary(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ PHYSICAL_ADDRESS PrimaryAddress,
    _In_ ULONG Pitch,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ BOOLEAN Visible)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PrimaryAddress);
    UNREFERENCED_PARAMETER(Pitch);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    UNREFERENCED_PARAMETER(Visible);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformPresentDisplayOnly(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PresentDisplayOnly);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformUpdatePointer(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    VDISP_CONTEXT *Context = Device->PlatformContext;
    return Context && Context->UpdatePointer ?
           Context->UpdatePointer(Device) : STATUS_NOT_SUPPORTED;
}


VOID
SoftGpuPlatformFillNodeMetadata(
    _In_ ULONG NodeOrdinal,
    _Out_ DXGKARG_GETNODEMETADATA *GetNodeMetadata)
{
    static const WCHAR FriendlyName[] = L"3D";

    UNREFERENCED_PARAMETER(NodeOrdinal);
    GetNodeMetadata->EngineType = DXGK_ENGINE_TYPE_3D;
    RtlCopyMemory(GetNodeMetadata->FriendlyName, FriendlyName, sizeof(FriendlyName));
}

VOID
SoftGpuPlatformInitializeTiming(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    if (Device != NULL)
        InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);
}

BOOLEAN
SoftGpuPlatformWaitForVerticalBlank(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    UNREFERENCED_PARAMETER(Device);
    return FALSE;
}

NTSTATUS
SoftGpuPlatformQueryScanLine(
    _In_ PSOFTGPU_DEVICE Device,
    _Inout_ PDXGKARG_GETSCANLINE GetScanLine)
{
    if (Device == NULL || GetScanLine == NULL || GetScanLine->VidPnTargetId != 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

MEMORY_CACHING_TYPE
SoftGpuPlatformSegmentCacheType(VOID)
{
    return MmCached;
}


NTSTATUS
SoftGpuPlatformSetDisplayPower(PSOFTGPU_DEVICE Device, BOOLEAN On)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(On);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformQueryDescriptor(PSOFTGPU_DEVICE Device, PDXGK_DEVICE_DESCRIPTOR Descriptor)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Descriptor);
    return STATUS_MONITOR_NO_DESCRIPTOR;
}
