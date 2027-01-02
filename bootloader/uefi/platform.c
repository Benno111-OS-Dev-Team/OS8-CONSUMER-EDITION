/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI platform tables, display, time and image start
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <blefi.h>
#include <arc/loaderblk.h>
#include <drivers/bootvid/framebuf.h>
#include <EdidActive.h>
#include <PciIo.h>
#include <SystemResourceTable.h>
#include <loader_firmware.h>
#include <loader_framebuffer.h>

#define FW_COLOR_BITS  32
#define FW_MASK_RED    0x000000FF
#define FW_MASK_GREEN  0x0000FF00
#define FW_MASK_BLUE   0x00FF0000
#define FW_MASK_UNUSED 0xFF000000

#define FW_EDID_BLOCK_SIZE              128
#define FW_EDID_VERSION_OFFSET          18
#define FW_EDID_REVISION_OFFSET         19
#define FW_EDID_FEATURE_OFFSET          24
#define FW_EDID_FEATURE_PREFERRED       0x02
#define FW_EDID_TIMING_OFFSET           54
#define FW_GOP_TRANSFORM_VERSION        1
#define FW_GOP_TRANSFORM_FIXED_SCANOUT  0x00000001

#define FW_SCAN_LINE_CANDIDATES 8

typedef struct _FW_GOP_TRANSFORM
{
    UINT32 Size;
    UINT32 Version;
    UINT32 Flags;
    UINT32 Rotation;
    UINT32 LogicalWidth;
    UINT32 LogicalHeight;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* LinearGop;
} FW_GOP_TRANSFORM, *PFW_GOP_TRANSFORM;

/* Apple Framebuffer Info ABI: OpenCorePkg/Include/Apple/Protocol/AppleFramebufferInfo.h.
 * Pre-GOP Intel Mac firmware exposes a linear BGRA framebuffer by this ABI. */
typedef struct _FW_APPLE_SCREEN_INFO FW_APPLE_SCREEN_INFO;
struct _FW_APPLE_SCREEN_INFO
{
    EFI_STATUS (EFIAPI *GetInfo)(FW_APPLE_SCREEN_INFO* This,
                                UINT64* BaseAddress,
                                UINT32* FrameBufferSize,
                                UINT32* BytesPerRow,
                                UINT32* Width,
                                UINT32* Height,
                                UINT32* Depth);
};

const USHORT FwApplicationSubsystem = IMAGE_SUBSYSTEM_EFI_APPLICATION;
/* UEFI 2.10 section 2.1.1: 32-bit ARM applications carry the Thumb mixed machine type. */
const BOOLEAN FwUefiFirmware = TRUE;
const USHORT FwApplicationMachine = (IMAGE_FILE_MACHINE_NATIVE == IMAGE_FILE_MACHINE_ARMNT) ?
                                    IMAGE_FILE_MACHINE_THUMB : IMAGE_FILE_MACHINE_NATIVE;

static EFI_GUID FwAcpi20Guid = EFI_ACPI_20_TABLE_GUID;
static EFI_GUID FwAcpi10Guid = ACPI_10_TABLE_GUID;
static EFI_GUID FwSmbios3Guid = SMBIOS3_TABLE_GUID;
static EFI_GUID FwSmbiosGuid = SMBIOS_TABLE_GUID;
static EFI_GUID FwGraphicsOutputGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_GUID FwAppleScreenInfoGuid =
    {0xe316e100, 0x0751, 0x4c49, {0x90, 0x56, 0x48, 0x6c, 0x7e, 0x47, 0x29, 0x03}};
static EFI_GUID FwLoadedImageProtocolGuid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static EFI_GUID FwDevicePathGuid = EFI_DEVICE_PATH_PROTOCOL_GUID;
static EFI_GUID FwPciIoGuid = EFI_PCI_IO_PROTOCOL_GUID;
static EFI_GUID FwEdidActiveGuid = EFI_EDID_ACTIVE_PROTOCOL_GUID;
static EFI_GUID FwSystemResourceTableGuid = EFI_SYSTEM_RESOURCE_TABLE_GUID;
static EFI_GUID FwGraphicsOutputTransformGuid =
    {0xac775d0f, 0x1199, 0x42e2, {0x92, 0x00, 0x71, 0xdc, 0x78, 0xaa, 0x65, 0xbb}};

static
PVOID
FwFindConfigurationTable(
    _In_ EFI_GUID* Guid)
{
    UINTN i;

    for (i = 0; i < GlobalSystemTable->NumberOfTableEntries; i++)
    {
        if (RtlEqualMemory(&GlobalSystemTable->ConfigurationTable[i].VendorGuid, Guid, sizeof(*Guid)))
            return GlobalSystemTable->ConfigurationTable[i].VendorTable;
    }

    return NULL;
}

PVOID
FwGetAcpiRootPointer(VOID)
{
    PVOID Table = FwFindConfigurationTable(&FwAcpi20Guid);

    return Table ? Table : FwFindConfigurationTable(&FwAcpi10Guid);
}

VOID
FwPrepareNetworkAdapters(VOID)
{
    UefiLattePandaPrepareNic();
}

PVOID
FwGetSmbiosEntryPoint(VOID)
{
    PVOID Table = FwFindConfigurationTable(&FwSmbios3Guid);

    return Table ? Table : FwFindConfigurationTable(&FwSmbiosGuid);
}

BOOLEAN
FwGetFirmwareResource(
    _In_ ULONG Index,
    _Out_ PLOADER_FIRMWARE_RESOURCE Resource)
{
    EFI_SYSTEM_RESOURCE_TABLE* Table = FwFindConfigurationTable(&FwSystemResourceTableGuid);
    EFI_SYSTEM_RESOURCE_ENTRY* Entry;

    if (!Table ||
        Table->FwResourceVersion != EFI_SYSTEM_RESOURCE_TABLE_FIRMWARE_RESOURCE_VERSION ||
        Table->FwResourceCount > Table->FwResourceCountMax ||
        Index >= Table->FwResourceCount)
    {
        return FALSE;
    }

    Entry = &((EFI_SYSTEM_RESOURCE_ENTRY*)(Table + 1))[Index];
    RtlZeroMemory(Resource, sizeof(*Resource));
    RtlCopyMemory(&Resource->FirmwareClass, &Entry->FwClass, sizeof(Resource->FirmwareClass));
    Resource->FirmwareType = Entry->FwType;
    Resource->FirmwareVersion = Entry->FwVersion;
    Resource->LowestSupportedFirmwareVersion = Entry->LowestSupportedFwVersion;
    Resource->CapsuleFlags = Entry->CapsuleFlags;
    Resource->LastAttemptVersion = Entry->LastAttemptVersion;
    Resource->LastAttemptStatus = Entry->LastAttemptStatus;
    return TRUE;
}

static
PFW_GOP_TRANSFORM
FwGetGopTransform(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* ConsoleGop)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* HandleGop;
    PFW_GOP_TRANSFORM Transform = NULL;
    EFI_HANDLE* Handles = NULL;
    UINTN HandleCount = 0;
    UINTN i;

    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol,
                                                   &FwGraphicsOutputTransformGuid,
                                                   NULL,
                                                   &HandleCount,
                                                   &Handles)) ||
        !Handles)
    {
        return NULL;
    }

    for (i = 0; i < HandleCount; i++)
    {
        HandleGop = NULL;
        if (EFI_ERROR(BootServices->HandleProtocol(Handles[i], &FwGraphicsOutputGuid, (VOID**)&HandleGop)) ||
            HandleGop != ConsoleGop)
        {
            continue;
        }

        if (EFI_ERROR(BootServices->HandleProtocol(Handles[i], &FwGraphicsOutputTransformGuid, (VOID**)&Transform)))
            Transform = NULL;
        break;
    }
    BootServices->FreePool(Handles);

    if (!Transform ||
        Transform->Version != FW_GOP_TRANSFORM_VERSION ||
        Transform->Size < sizeof(*Transform) ||
        Transform->Rotation > LoaderFramebufferRotation270 ||
        Transform->LogicalWidth != ConsoleGop->Mode->Info->HorizontalResolution ||
        Transform->LogicalHeight != ConsoleGop->Mode->Info->VerticalResolution ||
        !Transform->LinearGop)
    {
        return NULL;
    }

    return Transform;
}

static
VOID
FwGetDisplayPciLocation(
    _In_ EFI_GUID* Protocol,
    _In_ VOID* Display,
    _Inout_ PCM_FRAMEBUF_DEVICE_DATA Data)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    VOID* HandleDisplay;
    EFI_DEVICE_PATH_PROTOCOL* Path;
    EFI_PCI_IO_PROTOCOL* PciIo;
    EFI_HANDLE PciHandle;
    EFI_HANDLE* Handles = NULL;
    UINTN HandleCount = 0;
    UINTN Segment, Bus, Device, Function;
    UINTN i;

    ASSERT(Data->PciLocationValid == 0);

    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol,
                                                   Protocol,
                                                   NULL,
                                                   &HandleCount,
                                                   &Handles)) ||
        !Handles)
    {
        return;
    }

    for (i = 0; i < HandleCount; i++)
    {
        HandleDisplay = NULL;
        if (EFI_ERROR(BootServices->HandleProtocol(Handles[i], Protocol, (VOID**)&HandleDisplay)) ||
            HandleDisplay != Display)
        {
            continue;
        }

        Path = NULL;
        PciIo = NULL;
        if (EFI_ERROR(BootServices->HandleProtocol(Handles[i], &FwDevicePathGuid, (VOID**)&Path)) ||
            !Path ||
            EFI_ERROR(BootServices->LocateDevicePath(&FwPciIoGuid, &Path, &PciHandle)) ||
            EFI_ERROR(BootServices->HandleProtocol(PciHandle, &FwPciIoGuid, (VOID**)&PciIo)) ||
            !PciIo ||
            EFI_ERROR(PciIo->GetLocation(PciIo, &Segment, &Bus, &Device, &Function)) ||
            Segment > 0xFFFF ||
            Bus > 0xFF ||
            Device > 31 ||
            Function > 7)
        {
            break;
        }

        Data->PciSegment = (ULONG)Segment;
        Data->PciBus = (ULONG)Bus;
        Data->PciDevice = (ULONG)Device;
        Data->PciFunction = (ULONG)Function;
        Data->PciLocationValid = TRUE;
        break;
    }

    BootServices->FreePool(Handles);
}

static
UINT32
FwMeasureScanLine(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop,
    _In_ PCM_FRAMEBUF_DEVICE_DATA Data)
{
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info = Gop->Mode->Info;
    volatile ULONG* FrameBuffer = (volatile ULONG*)(ULONG_PTR)Gop->Mode->FrameBufferBase;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Saved, Magenta = {0xFF, 0x00, 0xFF, 0x00}, Green = {0x00, 0xFF, 0x00, 0x00};
    ULONG MagentaBits = Data->PixelMasks.RedMask | Data->PixelMasks.BlueMask;
    ULONG GreenBits = Data->PixelMasks.GreenMask;
    ULONG ColorBits = MagentaBits | GreenBits;
    ULONGLONG Last;
    UINT32 Candidates[FW_SCAN_LINE_CANDIDATES];
    UINT32 Count = 0, Kept = 0, ScanLine = 0, Candidate, i;

    if ((ULONGLONG)Info->PixelsPerScanLine * Info->VerticalResolution * sizeof(ULONG) == Gop->Mode->FrameBufferSize ||
        Info->VerticalResolution < 2 ||
        (ULONGLONG)Info->HorizontalResolution * Info->VerticalResolution * sizeof(ULONG) > Gop->Mode->FrameBufferSize ||
        (MagentaBits & GreenBits) != 0 ||
        MagentaBits == 0 ||
        GreenBits == 0)
    {
        return Info->PixelsPerScanLine;
    }

    Last = (Gop->Mode->FrameBufferSize - (ULONGLONG)Info->HorizontalResolution * sizeof(ULONG)) /
           ((ULONGLONG)(Info->VerticalResolution - 1) * sizeof(ULONG));
    ASSERT(Last >= Info->HorizontalResolution && Last <= MAXULONG / sizeof(ULONG));

    if (EFI_ERROR(Gop->Blt(Gop, &Saved, EfiBltVideoToBltBuffer, 0, 1, 0, 0, 1, 1, 0)))
        return Info->PixelsPerScanLine;

    if (!EFI_ERROR(Gop->Blt(Gop, &Magenta, EfiBltBufferToVideo, 0, 0, 0, 1, 1, 1, 0)))
    {
        MemoryBarrier();
        for (Candidate = Info->HorizontalResolution; Candidate <= Last; Candidate++)
        {
            if ((FrameBuffer[Candidate] & ColorBits) != MagentaBits)
                continue;

            if (Count == FW_SCAN_LINE_CANDIDATES)
            {
                Count = 0;
                break;
            }
            Candidates[Count++] = Candidate;
        }
    }

    if (Count != 0 && !EFI_ERROR(Gop->Blt(Gop, &Green, EfiBltBufferToVideo, 0, 0, 0, 1, 1, 1, 0)))
    {
        MemoryBarrier();
        for (i = 0; i < Count; i++)
        {
            if ((FrameBuffer[Candidates[i]] & ColorBits) == GreenBits)
            {
                ScanLine = Candidates[i];
                Kept++;
            }
        }
    }

    Gop->Blt(Gop, &Saved, EfiBltBufferToVideo, 0, 0, 0, 1, 1, 1, 0);

    return (Kept == 1) ? ScanLine : Info->PixelsPerScanLine;
}

static
EFI_GRAPHICS_OUTPUT_PROTOCOL*
FwGetLinearGop(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* ConsoleGop,
    _Out_ PFW_GOP_TRANSFORM* Transform)
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop = ConsoleGop;

    *Transform = NULL;
    if (!ConsoleGop || !ConsoleGop->Mode || !ConsoleGop->Mode->Info)
        return NULL;

    *Transform = FwGetGopTransform(ConsoleGop);
    if (*Transform)
        Gop = (*Transform)->LinearGop;

    if (!Gop->Mode ||
        !Gop->Mode->Info ||
        Gop->Mode->Info->PixelFormat >= PixelBltOnly ||
        Gop->Mode->FrameBufferBase == 0 ||
        Gop->Mode->FrameBufferSize == 0 ||
        Gop->Mode->FrameBufferSize > MAXULONG)
    {
        return NULL;
    }

    return Gop;
}

static
BOOLEAN
FwGetPreferredSize(
    _In_ EFI_HANDLE Handle,
    _Out_ PUINT32 Width,
    _Out_ PUINT32 Height)
{
    static const UINT8 Header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    EFI_EDID_ACTIVE_PROTOCOL* EdidActive = NULL;
    const UINT8* Timing;
    UINT8 Sum = 0;
    UINTN i;

    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(Handle, &FwEdidActiveGuid, (VOID**)&EdidActive)) ||
        !EdidActive ||
        !EdidActive->Edid ||
        EdidActive->SizeOfEdid < FW_EDID_BLOCK_SIZE)
    {
        return FALSE;
    }

    for (i = 0; i < FW_EDID_BLOCK_SIZE; i++)
        Sum = (UINT8)(Sum + EdidActive->Edid[i]);
    if (Sum != 0 || !RtlEqualMemory(EdidActive->Edid, Header, sizeof(Header)))
        return FALSE;

    /* Before revision 1.4 the first timing is the preferred one only when the feature byte says so. */
    if (EdidActive->Edid[FW_EDID_VERSION_OFFSET] != 1 ||
        (EdidActive->Edid[FW_EDID_REVISION_OFFSET] < 4 &&
         !(EdidActive->Edid[FW_EDID_FEATURE_OFFSET] & FW_EDID_FEATURE_PREFERRED)))
    {
        return FALSE;
    }

    Timing = EdidActive->Edid + FW_EDID_TIMING_OFFSET;
    *Width = Timing[2] | ((Timing[4] & 0xF0) << 4);
    *Height = Timing[5] | ((Timing[7] & 0xF0) << 4);
    return (Timing[0] != 0 || Timing[1] != 0) && *Width != 0 && *Height != 0;
}

/* Firmware can start a monitor below its own size, and a display without a driver keeps the mode it is handed. */
static
VOID
FwRaiseGopMode(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* ConsoleGop)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* HandleGop;
    PFW_GOP_TRANSFORM Transform;
    EFI_HANDLE* Handles = NULL;
    UINTN HandleCount = 0, InfoSize, i;
    UINT32 Width, Height, Mode, Previous;
    BOOLEAN Preferred = FALSE, Matches = FALSE;

    if (!ConsoleGop->Mode ||
        !ConsoleGop->Mode->Info ||
        FwGetGopTransform(ConsoleGop) ||
        EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol, &FwGraphicsOutputGuid, NULL, &HandleCount, &Handles)) ||
        !Handles)
    {
        return;
    }

    for (i = 0; i < HandleCount && !Preferred; i++)
    {
        HandleGop = NULL;
        if (!EFI_ERROR(BootServices->HandleProtocol(Handles[i], &FwGraphicsOutputGuid, (VOID**)&HandleGop)) &&
            HandleGop == ConsoleGop)
        {
            Preferred = FwGetPreferredSize(Handles[i], &Width, &Height);
        }
    }
    BootServices->FreePool(Handles);

    if (!Preferred ||
        ConsoleGop->Mode->Info->HorizontalResolution >= Width ||
        ConsoleGop->Mode->Info->VerticalResolution >= Height)
    {
        return;
    }

    Previous = ConsoleGop->Mode->Mode;
    for (Mode = 0; Mode < ConsoleGop->Mode->MaxMode && !Matches; Mode++)
    {
        Info = NULL;
        if (EFI_ERROR(ConsoleGop->QueryMode(ConsoleGop, Mode, &InfoSize, &Info)) || !Info)
            continue;
        Matches = Info->HorizontalResolution == Width &&
                  Info->VerticalResolution == Height &&
                  Info->PixelFormat < PixelBltOnly;
        BootServices->FreePool(Info);
        if (!Matches)
            continue;
        if (EFI_ERROR(ConsoleGop->SetMode(ConsoleGop, Mode)) ||
            !FwGetLinearGop(ConsoleGop, &Transform) ||
            (ULONGLONG)ConsoleGop->Mode->Info->HorizontalResolution * ConsoleGop->Mode->Info->VerticalResolution *
            (FW_COLOR_BITS / 8) > ConsoleGop->Mode->FrameBufferSize)
        {
            ConsoleGop->SetMode(ConsoleGop, Previous);
        }
    }
}

static
BOOLEAN
FwDescribeGop(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* ConsoleGop,
    _Out_ PCM_FRAMEBUF_DEVICE_DATA Data,
    _Out_ PULONGLONG Base,
    _Out_ PULONG Size)
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info;
    PFW_GOP_TRANSFORM Transform;

    if (!FwGetLinearGop(ConsoleGop, &Transform))
        return FALSE;

    FwRaiseGopMode(ConsoleGop);
    Gop = FwGetLinearGop(ConsoleGop, &Transform);
    if (!Gop)
        return FALSE;

    Info = Gop->Mode->Info;
    RtlZeroMemory(Data, sizeof(*Data));

    switch (Info->PixelFormat)
    {
        case PixelRedGreenBlueReserved8BitPerColor:
            Data->PixelMasks.RedMask = FW_MASK_RED;
            Data->PixelMasks.GreenMask = FW_MASK_GREEN;
            Data->PixelMasks.BlueMask = FW_MASK_BLUE;
            Data->PixelMasks.ReservedMask = FW_MASK_UNUSED;
            break;

        case PixelBlueGreenRedReserved8BitPerColor:
            Data->PixelMasks.RedMask = FW_MASK_BLUE;
            Data->PixelMasks.GreenMask = FW_MASK_GREEN;
            Data->PixelMasks.BlueMask = FW_MASK_RED;
            Data->PixelMasks.ReservedMask = FW_MASK_UNUSED;
            break;

        case PixelBitMask:
            Data->PixelMasks.RedMask = Info->PixelInformation.RedMask;
            Data->PixelMasks.GreenMask = Info->PixelInformation.GreenMask;
            Data->PixelMasks.BlueMask = Info->PixelInformation.BlueMask;
            Data->PixelMasks.ReservedMask = Info->PixelInformation.ReservedMask;
            break;

        default:
            return FALSE;
    }

    Data->ScreenWidth = Info->HorizontalResolution;
    Data->ScreenHeight = Info->VerticalResolution;
    Data->PixelsPerScanLine = FwMeasureScanLine(Gop, Data);
    Data->BitsPerPixel = FW_COLOR_BITS;
    Data->LogicalWidth = Info->HorizontalResolution;
    Data->LogicalHeight = Info->VerticalResolution;

    if (Transform)
    {
        if (Transform->Rotation == LoaderFramebufferRotation90 || Transform->Rotation == LoaderFramebufferRotation270)
        {
            if (Transform->LogicalWidth != Info->VerticalResolution || Transform->LogicalHeight != Info->HorizontalResolution)
                return FALSE;
        }
        else if (Transform->LogicalWidth != Info->HorizontalResolution || Transform->LogicalHeight != Info->VerticalResolution)
        {
            return FALSE;
        }

        if ((ULONGLONG)Info->VerticalResolution * Data->PixelsPerScanLine * (FW_COLOR_BITS / 8) > Gop->Mode->FrameBufferSize)
            return FALSE;

        Data->TransformFlags = (Transform->Flags & FW_GOP_TRANSFORM_FIXED_SCANOUT) ? LOADER_PARAMETER_FRAMEBUFFER_FLAG_FIXED_SCANOUT : 0;
        Data->Rotation = Transform->Rotation;
        Data->LogicalWidth = Transform->LogicalWidth;
        Data->LogicalHeight = Transform->LogicalHeight;
    }

    FwGetDisplayPciLocation(&FwGraphicsOutputGuid, ConsoleGop, Data);

    *Base = Gop->Mode->FrameBufferBase;
    *Size = (ULONG)Gop->Mode->FrameBufferSize;
    return TRUE;
}

/* Firmware that splits its console over several displays can list a GOP without a usable frame buffer first. */
static
BOOLEAN
FwFindFrameBuffer(
    _Out_ PCM_FRAMEBUF_DEVICE_DATA Data,
    _Out_ PULONGLONG Base,
    _Out_ PULONG Size)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop;
    EFI_HANDLE* Handles = NULL;
    UINTN HandleCount = 0;
    BOOLEAN Found = FALSE;
    UINTN i;

    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol,
                                                   &FwGraphicsOutputGuid,
                                                   NULL,
                                                   &HandleCount,
                                                   &Handles)) ||
        !Handles)
    {
        return FALSE;
    }

    for (i = 0; i < HandleCount && !Found; i++)
    {
        if (!EFI_ERROR(BootServices->HandleProtocol(Handles[i], &FwGraphicsOutputGuid, (VOID**)&Gop)))
            Found = FwDescribeGop(Gop, Data, Base, Size);
    }
    BootServices->FreePool(Handles);

    return Found;
}

/* No GOP on some Intel Macs. Use only a firmware-provided address and pitch;
 * neither UGA resolution alone nor an arbitrary PCI BAR identifies scanout. */
static
BOOLEAN
FwDescribeAppleScreen(
    _In_ FW_APPLE_SCREEN_INFO* Screen,
    _Out_ PCM_FRAMEBUF_DEVICE_DATA Data,
    _Out_ PULONGLONG Base,
    _Out_ PULONG Size)
{
    UINT64 Address = 0, Footprint;
    /* Some older Screen Info descriptions give the size as UINT64. Reserve
     * both words while calling the published UINT32 interface. */
    union { UINT64 Storage; UINT32 Size; } Reported = {0};
    UINT32 RowBytes = 0, Width = 0, Height = 0, Depth = 0;

    if (!Screen || !Screen->GetInfo ||
        EFI_ERROR(Screen->GetInfo(Screen, &Address, &Reported.Size,
                                  &RowBytes, &Width, &Height, &Depth)))
    {
        return FALSE;
    }

    Footprint = (UINT64)RowBytes * Height;
    if (!Address || (Address & 3) || Depth != FW_COLOR_BITS ||
        !Width || !Height || (RowBytes & 3) || RowBytes / 4 < Width ||
        !Footprint || Footprint > Reported.Size || Footprint > MAXULONG ||
        Address > (UINT64)((ULONG_PTR)-1) ||
        Footprint - 1 > (UINT64)((ULONG_PTR)-1) - Address)
    {
        return FALSE;
    }

    RtlZeroMemory(Data, sizeof(*Data));
    Data->ScreenWidth = Data->LogicalWidth = Width;
    Data->ScreenHeight = Data->LogicalHeight = Height;
    Data->BitsPerPixel = FW_COLOR_BITS;
    Data->PixelsPerScanLine = RowBytes / 4;
    Data->PixelMasks.RedMask = FW_MASK_BLUE;
    Data->PixelMasks.GreenMask = FW_MASK_GREEN;
    Data->PixelMasks.BlueMask = FW_MASK_RED;
    Data->PixelMasks.ReservedMask = FW_MASK_UNUSED;
    Data->TransformFlags = LOADER_PARAMETER_FRAMEBUFFER_FLAG_FIXED_SCANOUT;
    FwGetDisplayPciLocation(&FwAppleScreenInfoGuid, Screen, Data);
    *Base = Address;
    *Size = (ULONG)Footprint;
    return TRUE;
}

static
BOOLEAN
FwFindAppleScreen(
    _Out_ PCM_FRAMEBUF_DEVICE_DATA Data,
    _Out_ PULONGLONG Base,
    _Out_ PULONG Size)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_HANDLE* Handles = NULL;
    UINTN Count = 0, i;
    FW_APPLE_SCREEN_INFO* Screen;
    BOOLEAN Found = FALSE;

    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol, &FwAppleScreenInfoGuid,
                                                    NULL, &Count, &Handles)) || !Handles)
        return FALSE;

    for (i = 0; i < Count && !Found; i++)
    {
        Screen = NULL;
        if (!EFI_ERROR(BootServices->HandleProtocol(Handles[i], &FwAppleScreenInfoGuid,
                                                     (VOID**)&Screen)))
            Found = FwDescribeAppleScreen(Screen, Data, Base, Size);
    }
    BootServices->FreePool(Handles);
    return Found;
}

/* UEFI 2.10 section 14.4.18 describes a PCI BAR using ACPI QWORD
 * address space descriptors (large item 0x8a, 43-byte payload). Accept
 * only identity-mapped PCI memory; do not infer translated or missing
 * addresses from the BAR registers or write all ones to probe the BAR. */
static
BOOLEAN
FwMacBarContainsFrameBuffer(
    _In_ EFI_PCI_IO_PROTOCOL* PciIo,
    _In_ ULONGLONG Base,
    _In_ ULONG Size)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    UINT8 Bar;
    UCHAR* Resource;
    ULONGLONG Start, Length;
    BOOLEAN Match;

    if (!PciIo->GetBarAttributes || !Size)
        return FALSE;

    for (Bar = 0; Bar < 6; ++Bar)
    {
        Resource = NULL;
        if (EFI_ERROR(PciIo->GetBarAttributes(PciIo, Bar, NULL, (VOID**)&Resource)) || !Resource)
            continue;

        Match = FALSE;
        /* Read only a complete first memory descriptor, never guess at a
         * malformed list or a device with a nonzero translation offset. */
        if (Resource[0] == 0x8a && Resource[1] == 43 && Resource[2] == 0 &&
            Resource[3] == 0 && LeUlonglong(Resource + 30) == 0)
        {
            Start = LeUlonglong(Resource + 14);
            Length = LeUlonglong(Resource + 38);
            Match = Start != 0 && Length != 0 && Length - 1 <= (UINT64)-1 - Start &&
                    Base >= Start && Size <= Length && Base - Start <= Length - Size;
        }
        BootServices->FreePool(Resource);
        if (Match)
            return TRUE;
    }
    return FALSE;
}

typedef struct _FW_MAC_DISPLAY_PCI
{
    EFI_PCI_IO_PROTOCOL* PciIo;
    UINTN Segment, Bus, Device, Function;
    BOOLEAN Vga;
} FW_MAC_DISPLAY_PCI;

static
BOOLEAN
FwMacDisplayPci(
    _In_ EFI_HANDLE Handle,
    _Out_ FW_MAC_DISPLAY_PCI* Display,
    _Out_ PBOOLEAN Known)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    ULONG ClassCode;

    *Known = FALSE;
    RtlZeroMemory(Display, sizeof(*Display));
    if (EFI_ERROR(BootServices->HandleProtocol(Handle, &FwPciIoGuid, (VOID**)&Display->PciIo)) ||
        !Display->PciIo || !Display->PciIo->Pci.Read ||
        EFI_ERROR(Display->PciIo->Pci.Read(Display->PciIo, EfiPciIoWidthUint32, 8, 1, &ClassCode)) ||
        ClassCode == MAXULONG)
    {
        return FALSE;
    }

    if ((ClassCode >> 24) != 0x03 && (ClassCode >> 16) != 0x0001)
    {
        *Known = TRUE;
        return FALSE;
    }

    if (!Display->PciIo->GetLocation ||
        EFI_ERROR(Display->PciIo->GetLocation(Display->PciIo, &Display->Segment, &Display->Bus,
                                             &Display->Device, &Display->Function)) ||
        Display->Segment > 0xffff || Display->Bus > 0xff || Display->Device > 31 || Display->Function > 7)
    {
        return FALSE;
    }

    /* PCI class 03:00 is VGA; class 00:01 is a pre-PCI-2.0 VGA device. */
    Display->Vga = (ClassCode >> 16) == 0x0300 || (ClassCode >> 16) == 0x0001;
    *Known = TRUE;
    return TRUE;
}

static
VOID
FwMacEnableVgaDecode(
    _In_ EFI_PCI_IO_PROTOCOL* PciIo)
{
    UINT64 Current, Supported, Enable, After;
    EFI_STATUS Status;
    const UINT64 Decode = EFI_PCI_IO_ATTRIBUTE_MEMORY | EFI_PCI_IO_ATTRIBUTE_IO |
                          EFI_PCI_IO_ATTRIBUTE_VGA_MEMORY | EFI_PCI_IO_ATTRIBUTE_VGA_IO;

    if (!PciIo->Attributes ||
        EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationGet, 0, &Current)) ||
        EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationSupported, 0, &Supported)))
    {
        FwDebugPrint("iMac EFI: PCI attribute query unavailable; retaining firmware settings\n");
        return;
    }

    Enable = Decode & Supported & ~Current;
    if (!Enable)
    {
        FwDebugPrint("iMac EFI: no supported VGA decode attributes to enable\n");
        return;
    }

    /* Ask the firmware PCI bus driver to route legacy VGA through the
     * bridges; never enable bus mastering, rewrite BARs or touch ROMs. */
    Status = PciIo->Attributes(PciIo, EfiPciIoAttributeOperationEnable, Enable, NULL);
    if (!EFI_ERROR(Status) &&
        !EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationGet, 0, &After)) &&
        (After & Enable) == Enable)
    {
        FwDebugPrint("iMac EFI: enabled supported display PCI/VGA decode attributes\n");
        return;
    }

    /* A broken firmware can partially apply a failed request. Undo only
     * newly requested bits, leaving the original scanout attributes alone. */
    if (EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationDisable, Enable, NULL)) ||
        EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationGet, 0, &After)) ||
        (After & Decode) != (Current & Decode))
        FwDebugPrint("iMac EFI: VGA decode request and rollback failed; restart without IMACDISPLAYCOMPAT\n");
    else
        FwDebugPrint("iMac EFI: VGA decode request failed; retained original PCI attributes\n");
}

static
VOID
FwMacDisplayCompatibility(
    _Inout_ PCM_FRAMEBUF_DEVICE_DATA Data,
    _In_ ULONGLONG Base,
    _In_ ULONG Size,
    _In_ ULONG Flags)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_HANDLE* Handles = NULL;
    UINTN Count = 0, i, DisplayCount = 0, OwnerMatches = 0;
    FW_MAC_DISPLAY_PCI Display, Owner = {0};
    BOOLEAN HavePath = Data->PciLocationValid != 0;
    BOOLEAN Complete = TRUE, Known, HaveOwner;
    CHAR Message[128];

    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol, &FwPciIoGuid, NULL, &Count, &Handles)) ||
        !Handles)
    {
        FwDebugPrint("iMac EFI: PCI I/O handles unavailable; retaining framebuffer handoff\n");
        return;
    }

    for (i = 0; i < Count; ++i)
    {
        if (!FwMacDisplayPci(Handles[i], &Display, &Known))
        {
            if (!Known)
                Complete = FALSE;
            continue;
        }

        ++DisplayCount;
        /* Trust a valid firmware path first; only query BAR apertures
         * when the old Apple console could not identify its PCI device. */
        if (HavePath ?
            (Display.Segment == Data->PciSegment && Display.Bus == Data->PciBus &&
             Display.Device == Data->PciDevice && Display.Function == Data->PciFunction) :
            FwMacBarContainsFrameBuffer(Display.PciIo, Base, Size))
        {
            Owner = Display;
            ++OwnerMatches;
        }
    }

    HaveOwner = Complete && OwnerMatches == 1;
    if (HaveOwner)
    {
        Data->PciSegment = (ULONG)Owner.Segment;
        Data->PciBus = (ULONG)Owner.Bus;
        Data->PciDevice = (ULONG)Owner.Device;
        Data->PciFunction = (ULONG)Owner.Function;
        Data->PciLocationValid = TRUE;
        RtlStringCbPrintfA(Message, sizeof(Message), "iMac EFI: boot display PCI %04lx:%02lx:%02lx.%lu (%s)\n",
                           Data->PciSegment, Data->PciBus, Data->PciDevice, Data->PciFunction,
                           HavePath ? "firmware path" : "framebuffer BAR");
        FwDebugPrint(Message);
    }
    else
    {
        FwDebugPrint("iMac EFI: no unambiguous framebuffer PCI owner; retained original handoff\n");
    }

    if (Flags & FW_FRAMEBUFFER_IMAC_VGA)
    {
        if (HaveOwner && Owner.Vga && DisplayCount == 1)
            FwMacEnableVgaDecode(Owner.PciIo);
        else
            FwDebugPrint("iMac EFI: VGA decode change skipped (ambiguous or non-VGA display)\n");
    }

    BootServices->FreePool(Handles);
}

BOOLEAN
FwGetFrameBuffer(
    _Out_ PCM_FRAMEBUF_DEVICE_DATA Data,
    _Out_ PULONGLONG Base,
    _Out_ PULONG Size,
    _In_ ULONG Flags)
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop = NULL;
    BOOLEAN Found;

    Found = !EFI_ERROR(GlobalSystemTable->BootServices->LocateProtocol(&FwGraphicsOutputGuid, NULL, (VOID**)&Gop)) &&
            FwDescribeGop(Gop, Data, Base, Size);

    if (!Found)
        Found = FwFindFrameBuffer(Data, Base, Size) || FwFindAppleScreen(Data, Base, Size);

    if (Flags & FW_FRAMEBUFFER_IMAC)
    {
        if (!Found)
            FwDebugPrint("iMac EFI: no usable GOP/Apple framebuffer; display PCI workaround skipped\n");
        else if (!Data->PciLocationValid || (Flags & FW_FRAMEBUFFER_IMAC_VGA))
            FwMacDisplayCompatibility(Data, *Base, *Size, Flags);
    }
    return Found;
}

BOOLEAN
FwGetTime(
    _Out_ PTIME_FIELDS Time)
{
    EFI_TIME EfiTime;

    if (EFI_ERROR(GlobalSystemTable->RuntimeServices->GetTime(&EfiTime, NULL)))
        return FALSE;

    RtlZeroMemory(Time, sizeof(*Time));
    Time->Year = EfiTime.Year;
    Time->Month = EfiTime.Month;
    Time->Day = EfiTime.Day;
    Time->Hour = EfiTime.Hour;
    Time->Minute = EfiTime.Minute;
    Time->Second = EfiTime.Second;
    Time->Milliseconds = (CSHORT)(EfiTime.Nanosecond / 1000000);
    return TRUE;
}

PCWSTR
FwGetLoadOptions(
    _Out_ PULONG Chars)
{
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;

    *Chars = 0;

    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(GlobalImageHandle,
                                                                  &FwLoadedImageProtocolGuid,
                                                                  (VOID**)&LoadedImage)) ||
        !LoadedImage->LoadOptions)
    {
        return NULL;
    }

    *Chars = LoadedImage->LoadOptionsSize / sizeof(WCHAR);
    return LoadedImage->LoadOptions;
}

BOOLEAN
FwGetBootPartition(
    _Out_ PULONG PartitionNumber,
    _Out_writes_bytes_(16) PUCHAR Signature,
    _Out_ PBOOLEAN IsGpt)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_DEVICE_PATH_PROTOCOL* Node;
    HARDDRIVE_DEVICE_PATH* HardDrive;
    EFI_HANDLE Device = FwGetBootDeviceHandle();

    if (!Device ||
        EFI_ERROR(BootServices->HandleProtocol(Device, &FwDevicePathGuid, (VOID**)&Node)))
    {
        return FALSE;
    }

    for (; !IsDevicePathEnd(Node); Node = NextDevicePathNode(Node))
    {
        if (DevicePathType(Node) != MEDIA_DEVICE_PATH ||
            DevicePathSubType(Node) != MEDIA_HARDDRIVE_DP)
        {
            continue;
        }

        HardDrive = (HARDDRIVE_DEVICE_PATH*)Node;
        if (HardDrive->SignatureType != SIGNATURE_TYPE_GUID &&
            HardDrive->SignatureType != SIGNATURE_TYPE_MBR)
        {
            return FALSE;
        }

        *PartitionNumber = HardDrive->PartitionNumber;
        *IsGpt = (HardDrive->SignatureType == SIGNATURE_TYPE_GUID);
        RtlCopyMemory(Signature, HardDrive->Signature, 16);
        return TRUE;
    }

    return FALSE;
}

EFI_DEVICE_PATH_PROTOCOL*
UefiFileDevicePath(
    _In_ EFI_HANDLE Device,
    _In_z_ PCWSTR Path)
{
    EFI_DEVICE_PATH_PROTOCOL *DevicePath, *Node, *FilePath;
    UINTN DeviceSize, NodeSize, Length;
    UINT8 *Buffer;

    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(
            Device, &FwDevicePathGuid, (VOID **)&DevicePath)))
    {
        return NULL;
    }

    for (Node = DevicePath; !IsDevicePathEnd(Node); Node = NextDevicePathNode(Node))
        ;
    DeviceSize = (UINT8 *)Node - (UINT8 *)DevicePath;
    for (Length = 0; Path[Length] != 0; Length++)
        ;
    NodeSize = sizeof(EFI_DEVICE_PATH_PROTOCOL) + (Length + 1) * sizeof(CHAR16);
    if (NodeSize > 0xFFFF ||
        EFI_ERROR(GlobalSystemTable->BootServices->AllocatePool(
            EfiLoaderData, DeviceSize + NodeSize + sizeof(EFI_DEVICE_PATH_PROTOCOL), (VOID **)&Buffer)))
    {
        return NULL;
    }

    RtlCopyMemory(Buffer, DevicePath, DeviceSize);
    FilePath = (EFI_DEVICE_PATH_PROTOCOL *)(Buffer + DeviceSize);
    FilePath->Type = MEDIA_DEVICE_PATH;
    FilePath->SubType = MEDIA_FILEPATH_DP;
    FilePath->Length[0] = (UINT8)NodeSize;
    FilePath->Length[1] = (UINT8)(NodeSize >> 8);
    RtlCopyMemory(FilePath + 1, Path, (Length + 1) * sizeof(CHAR16));
    Node = (EFI_DEVICE_PATH_PROTOCOL *)(Buffer + DeviceSize + NodeSize);
    Node->Type = END_DEVICE_PATH_TYPE;
    Node->SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
    Node->Length[0] = sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Node->Length[1] = 0;
    return (EFI_DEVICE_PATH_PROTOCOL *)Buffer;
}

EFI_STATUS
UefiLoadImage(
    _In_opt_ EFI_DEVICE_PATH_PROTOCOL* DevicePath,
    _In_reads_bytes_opt_(Size) PVOID Image,
    _In_ UINTN Size,
    _Out_ EFI_HANDLE* Handle)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_HANDLE Loaded = NULL;
    EFI_STATUS Status;

    *Handle = NULL;
    Status = BootServices->LoadImage(FALSE, GlobalImageHandle, DevicePath, Image, Size, &Loaded);
    if (Status == EFI_SECURITY_VIOLATION && Loaded)
        BootServices->UnloadImage(Loaded);
    if (Status == EFI_SECURITY_VIOLATION || Status == EFI_ACCESS_DENIED)
    {
        FwPrint(L"Secure Boot does not allow this image to run.\r\n");
        return Status;
    }

    if (!EFI_ERROR(Status))
    {
        ASSERT(Loaded != NULL);
        *Handle = Loaded;
    }
    return Status;
}

BOOLEAN
FwStartImage(
    _In_z_ PCWSTR Path,
    _In_reads_bytes_(Size) PVOID Image,
    _In_ ULONG Size,
    _In_ PCWSTR LoadOptions,
    _Out_ PBOOLEAN Cancelled)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_DEVICE_PATH_PROTOCOL* FilePath = NULL;
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    EFI_HANDLE BootDevice, Handle;
    EFI_STATUS Status;

    *Cancelled = FALSE;

    /* Secure Boot refuses a buffer image without a device path; naming it on the boot device keeps that the image's device */
    FwBootStatus("Boot manager: resolving firmware image device");
    BootDevice = FwGetBootDeviceHandle();
    if (BootDevice)
        FilePath = UefiFileDevicePath(BootDevice, Path);
    FwBootStatus("Boot manager: UEFI LoadImage (loading OS loader)");
    Status = UefiLoadImage(FilePath, Image, Size, &Handle);
    if (FilePath)
        BootServices->FreePool(FilePath);
    if (EFI_ERROR(Status))
        return FALSE;

    if (EFI_ERROR(BootServices->HandleProtocol(Handle,
                                               &FwLoadedImageProtocolGuid,
                                               (VOID**)&LoadedImage)))
    {
        BootServices->UnloadImage(Handle);
        return FALSE;
    }

    LoadedImage->LoadOptions = (VOID*)LoadOptions;
    LoadedImage->LoadOptionsSize = (UINT32)((wcslen(LoadOptions) + 1) * sizeof(WCHAR));

    FwBootStatus("Boot manager: closing boot logs");
    UdpLogSuspend();
    BootLogClose();
    FwBootStatus("Boot manager: UEFI StartImage (entering OS loader)");
    Status = BootServices->StartImage(Handle, NULL, NULL);
    UdpLogResume();
    *Cancelled = (Status == EFI_ABORTED);
    return !EFI_ERROR(Status);
}

BOOLEAN
FwStartFirmwareApplication(
    _In_ PVOID Device,
    _In_ PCWSTR Path,
    _In_opt_ PCWSTR LoadOptions)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_DEVICE_PATH_PROTOCOL *DevicePath, *Node, *FilePath;
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    EFI_HANDLE Handle;
    SIZE_T DeviceSize, NodeSize;
    PUCHAR Buffer;
    ULONG i;

    if (EFI_ERROR(BootServices->HandleProtocol(Device, &FwDevicePathGuid, (VOID**)&DevicePath)))
        return FALSE;

    for (Node = DevicePath; !IsDevicePathEnd(Node); Node = NextDevicePathNode(Node))
        ;

    DeviceSize = (PUCHAR)Node - (PUCHAR)DevicePath;
    NodeSize = sizeof(EFI_DEVICE_PATH_PROTOCOL) + (wcslen(Path) + 1) * sizeof(WCHAR);
    if (NodeSize > MAXUSHORT)
        return FALSE;

    Buffer = FwAllocate(DeviceSize + NodeSize + sizeof(EFI_DEVICE_PATH_PROTOCOL));
    if (!Buffer)
        return FALSE;

    RtlCopyMemory(Buffer, DevicePath, DeviceSize);
    FilePath = (EFI_DEVICE_PATH_PROTOCOL*)(Buffer + DeviceSize);
    FilePath->Type = MEDIA_DEVICE_PATH;
    FilePath->SubType = MEDIA_FILEPATH_DP;
    FilePath->Length[0] = (UINT8)NodeSize;
    FilePath->Length[1] = (UINT8)(NodeSize >> 8);
    for (i = 0; Path[i] != UNICODE_NULL; i++)
    {
        ((PUCHAR)(FilePath + 1))[i * 2] = (UCHAR)Path[i];
        ((PUCHAR)(FilePath + 1))[i * 2 + 1] = (UCHAR)(Path[i] >> 8);
    }
    ((PUCHAR)(FilePath + 1))[i * 2] = 0;
    ((PUCHAR)(FilePath + 1))[i * 2 + 1] = 0;

    Node = (EFI_DEVICE_PATH_PROTOCOL*)(Buffer + DeviceSize + NodeSize);
    Node->Type = END_DEVICE_PATH_TYPE;
    Node->SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
    Node->Length[0] = sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Node->Length[1] = 0;

    if (EFI_ERROR(UefiLoadImage((EFI_DEVICE_PATH_PROTOCOL*)Buffer, NULL, 0, &Handle)))
    {
        FwFree(Buffer);
        return FALSE;
    }

    FwFree(Buffer);

    if (LoadOptions)
    {
        if (EFI_ERROR(BootServices->HandleProtocol(Handle, &FwLoadedImageProtocolGuid, (VOID**)&LoadedImage)))
        {
            BootServices->UnloadImage(Handle);
            return FALSE;
        }

        LoadedImage->LoadOptions = (VOID*)LoadOptions;
        LoadedImage->LoadOptionsSize = (UINT32)((wcslen(LoadOptions) + 1) * sizeof(WCHAR));
    }

    return !EFI_ERROR(BootServices->StartImage(Handle, NULL, NULL));
}

BOOLEAN
FwGetLoaderImage(
    _Out_ PVOID* Base,
    _Out_ PSIZE_T Size)
{
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;

    if (EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(GlobalImageHandle,
                                                                  &FwLoadedImageProtocolGuid,
                                                                  (VOID**)&LoadedImage)))
    {
        return FALSE;
    }

    *Base = LoadedImage->ImageBase;
    *Size = (SIZE_T)LoadedImage->ImageSize;
    return TRUE;
}

BOOLEAN
FwGetImageDirectory(
    _Out_writes_z_(Chars) PWSTR Directory,
    _In_ ULONG Chars)
{
    EFI_LOADED_IMAGE_PROTOCOL* LoadedImage;
    EFI_DEVICE_PATH_PROTOCOL* Node;
    PUCHAR Name;
    ULONG Length, i, End = 0;

    if (Chars == 0 ||
        EFI_ERROR(GlobalSystemTable->BootServices->HandleProtocol(GlobalImageHandle,
                                                                  &FwLoadedImageProtocolGuid,
                                                                  (VOID**)&LoadedImage)) ||
        !LoadedImage->FilePath)
    {
        return FALSE;
    }

    Node = LoadedImage->FilePath;
    if (DevicePathType(Node) != MEDIA_DEVICE_PATH || DevicePathSubType(Node) != MEDIA_FILEPATH_DP)
        return FALSE;

    Name = (PUCHAR)Node + sizeof(EFI_DEVICE_PATH_PROTOCOL);
    Length = (ULONG)(DevicePathNodeLength(Node) - sizeof(EFI_DEVICE_PATH_PROTOCOL)) / sizeof(WCHAR);

    for (i = 0; i < Length && i < Chars - 1; i++)
    {
        Directory[i] = (WCHAR)(Name[i * 2] | (Name[i * 2 + 1] << 8));
        if (Directory[i] == UNICODE_NULL)
            break;
        if (Directory[i] == L'\\')
            End = i + 1;
    }

    Directory[End] = UNICODE_NULL;
    return End != 0;
}

BOOLEAN
FwGetEdid(
    _Out_writes_bytes_(Size) PUCHAR Edid,
    _In_ ULONG Size)
{
    EFI_EDID_ACTIVE_PROTOCOL* EdidActive;

    if (EFI_ERROR(GlobalSystemTable->BootServices->LocateProtocol(&FwEdidActiveGuid,
                                                                  NULL,
                                                                  (VOID**)&EdidActive)) ||
        !EdidActive->Edid ||
        EdidActive->SizeOfEdid < Size)
    {
        return FALSE;
    }

    RtlCopyMemory(Edid, EdidActive->Edid, Size);
    return TRUE;
}
