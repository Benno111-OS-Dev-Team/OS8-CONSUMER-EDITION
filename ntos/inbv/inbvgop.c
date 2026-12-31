/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI GOP-specific boot UI helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF (arif.ing@outlook.com)
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>
#include <drivers/bootvid/bootvid.h>
#include "logo.h"
#include "resource.h"
#include "inbvgop.h"
#include <drivers/bootvid/startup_layout.h>


#ifndef BI_RGB
#define BI_RGB 0
#endif
#ifndef BI_BITFIELDS
#define BI_BITFIELDS 3
#endif
#define INBV_LOGO_FRAME_MS          15
#define INBV_LOGO_POOL_TAG          'oLbI'
#define INBV_LOGO_PROGRESS_MAX      INBV_STARTUP_PROGRESS_MAX
#define INBV_LOGO_PROGRESS_CEILING  9500
#define INBV_LOGO_PROGRESS_SHARE    5
#define INBV_LOGO_RED               0xE0
#define INBV_LOGO_GREEN             0xE0
#define INBV_LOGO_BLUE              0xE0

typedef INBV_STARTUP_RECT INBV_GOP_RECT, *PINBV_GOP_RECT;

typedef struct _INBV_LOGO_STATE
{
    INBV_STARTUP_RECT Bar;
    PULONG Row;
    ULONG TrackColor, FillColor;
    BOOLEAN Native;
} INBV_LOGO_STATE;

typedef struct _INBV_STATUS_LINE
{
    ULONG Top;
    ULONG Height;
    ULONG Width;
    ULONG CharWidth;
    ULONG PixelTop;
    ULONG PixelHeight;
    ULONG PixelWidth;
    PUCHAR Coverage;
    PULONG Row;
    ULONG Lut[256];
    BOOLEAN Ready;
} INBV_STATUS_LINE;

static INBV_LOGO_STATE g_Logo;
static INBV_STATUS_LINE g_Status;
static LONG    g_LogoTarget;
static KEVENT  g_LogoStop;
static KEVENT  g_LogoDone;
static BOOLEAN g_LogoReady = FALSE;

static VOID
InbvGopFillStatusBand(VOID)
{
    VidSolidColorFill(0, g_Status.Top, g_Status.Width - 1, g_Status.Top + g_Status.Height - 1, BV_COLOR_BLACK);
}

static VOID
InbvGopStatusFree(
    _In_opt_ PUCHAR Coverage,
    _In_opt_ PULONG Row)
{
    if (Coverage)
        ExFreePoolWithTag(Coverage, INBV_LOGO_POOL_TAG);
    if (Row)
        ExFreePoolWithTag(Row, INBV_LOGO_POOL_TAG);
    g_Status.Coverage = NULL;
    g_Status.Row = NULL;
}

extern VOID NTAPI InbvAcquireLock(VOID);
extern VOID NTAPI InbvReleaseLock(VOID);

CODE_SEG("INIT")
static
BOOLEAN
InbvGopQueryInfo(
    _Out_ LOADER_PARAMETER_FRAMEBUFFER *FbInfo)
{
    if (!FbInfo)
        return FALSE;

    RtlZeroMemory(FbInfo, sizeof(*FbInfo));

    if (!InbvGetGopFrameBufferInfo(FbInfo))
        return FALSE;

    if (FbInfo->FrameBufferSize == 0 ||
        FbInfo->HorizontalResolution == 0 ||
        FbInfo->VerticalResolution == 0)
    {
        return FALSE;
    }

    return TRUE;
}

static ULONG InbvMaskShift(ULONG Mask)
{
    ULONG Shift = 0;
    if (!Mask) return 0;
    while ((Mask & 1) == 0) { Shift++; Mask >>= 1; }
    return Shift;
}

static ULONG InbvMaskMax(ULONG Mask)
{
    ULONG Value = 0;
    while (Mask) { Value = (Value << 1) | 1; Mask >>= 1; }
    return Value;
}

static ULONG InbvPackColor(ULONG RedMask, ULONG GreenMask, ULONG BlueMask,
                           ULONG RedShift, ULONG GreenShift, ULONG BlueShift,
                           ULONG RedMax, ULONG GreenMax, ULONG BlueMax,
                           UCHAR r, UCHAR g, UCHAR b)
{
    ULONG R = RedMask   ? ((ULONG)r * RedMax   + 127) / 255 : 0;
    ULONG G = GreenMask ? ((ULONG)g * GreenMax + 127) / 255 : 0;
    ULONG B = BlueMask  ? ((ULONG)b * BlueMax  + 127) / 255 : 0;
    return (RedMask   ? ((R << RedShift)   & RedMask)   : 0) |
           (GreenMask ? ((G << GreenShift) & GreenMask) : 0) |
           (BlueMask  ? ((B << BlueShift)  & BlueMask)  : 0);
}

static ULONG
InbvGopNormalizeDpi(ULONG Dpi)
{
    if (Dpi < LOADER_PARAMETER_FRAMEBUFFER_DPI_MIN || Dpi > LOADER_PARAMETER_FRAMEBUFFER_DPI_MAX)
    {
        return LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT;
    }

    return Dpi;
}

static ULONG
InbvGopScaleForDpi(ULONG Value, ULONG Dpi)
{
    return (ULONG)(((ULONGLONG)Value * InbvGopNormalizeDpi(Dpi) +
                    LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT / 2) /
                   LOADER_PARAMETER_FRAMEBUFFER_DPI_DEFAULT);
}

static BOOLEAN
InbvGopValidateWordmarkHeader(_In_ const BITMAPINFOHEADER *Header)
{
    if (!Header ||
        Header->biSize < sizeof(BITMAPINFOHEADER) ||
        Header->biPlanes != 1 ||
        Header->biWidth <= 0 ||
        Header->biHeight == 0 ||
        Header->biHeight == (LONG)MINLONG)
    {
        return FALSE;
    }

    if (Header->biBitCount == 4)
        return Header->biCompression == BI_RGB;

    if (Header->biBitCount == 32)
    {
        return Header->biCompression == BI_RGB || Header->biCompression == BI_BITFIELDS;
    }

    return FALSE;
}

static VOID
InbvGopLogoResetState(VOID)
{
    if (g_Logo.Row)
        ExFreePoolWithTag(g_Logo.Row, INBV_LOGO_POOL_TAG);
    RtlZeroMemory(&g_Logo, sizeof(g_Logo));
}

static BOOLEAN
InbvGopLogoBlit(ULONG Progress)
{
    const INBV_LOGO_STATE *S = &g_Logo;
    const INBV_STARTUP_RECT *Bar = &S->Bar;
    ULONG Filled = InbvStartupFilledWidth(Bar->Width, Progress);
    ULONG x, y;

    InbvAcquireLock();
    if (!InbvIsBootDriverInstalled() ||
        InbvGetDisplayState() != INBV_DISPLAY_STATE_OWNED)
    {
        InbvReleaseLock();
        return FALSE;
    }

    if (S->Native)
    {
        for (y = 0; y < Bar->Height; ++y)
        {
            for (x = 0; x < Bar->Width; ++x)
                S->Row[x] = InbvStartupRoundedPixel(Filled, Bar->Height, x, y) ? S->FillColor :
                            InbvStartupRoundedPixel(Bar->Width, Bar->Height, x, y) ? S->TrackColor : 0;
            VidBufferToScreenBlt((PUCHAR)S->Row, Bar->X, Bar->Y + y,
                                 Bar->Width, 1, Bar->Width * sizeof(ULONG));
        }
    }
    else
    {
        for (y = 0; y < Bar->Height; ++y)
        {
            ULONG Left = 0, FillLeft = 0;
            while (Left < Bar->Width && !InbvStartupRoundedPixel(Bar->Width, Bar->Height, Left, y))
                ++Left;
            if (Left < Bar->Width / 2)
                VidSolidColorFill(Bar->X + Left, Bar->Y + y, Bar->X + Bar->Width - 1 - Left,
                                  Bar->Y + y, BV_COLOR_DARK_GRAY);
            while (FillLeft < Filled && !InbvStartupRoundedPixel(Filled, Bar->Height, FillLeft, y))
                ++FillLeft;
            if (FillLeft < Filled && FillLeft <= (Filled - 1) / 2)
                VidSolidColorFill(Bar->X + FillLeft, Bar->Y + y, Bar->X + Filled - 1 - FillLeft,
                                  Bar->Y + y, BV_COLOR_LIGHT_GRAY);
        }
    }
    InbvReleaseLock();
    return TRUE;
}

static VOID NTAPI
InbvGopLogoThread(PVOID Context)
{
    LARGE_INTEGER Delay;
    ULONG Shown = MAXULONG, Target;

    UNREFERENCED_PARAMETER(Context);
    Delay.QuadPart = -(LONGLONG)INBV_LOGO_FRAME_MS * 10000;

    do
    {
        Target = (ULONG)ReadNoFence(&g_LogoTarget);
        if (Target != Shown)
        {
            if (!InbvGopLogoBlit(Target))
                break;
            Shown = Target;
        }
    } while (KeWaitForSingleObject(&g_LogoStop, Executive, KernelMode,
                                   FALSE, &Delay) == STATUS_TIMEOUT);

    InbvGopLogoBlit((ULONG)ReadNoFence(&g_LogoTarget));
    InbvGopLogoResetState();
    KeSetEvent(&g_LogoDone, IO_NO_INCREMENT, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

CODE_SEG("INIT")
static BOOLEAN
InbvGopLogoSetup(
    _In_ const INBV_STARTUP_RECT *Bar,
    _In_ BOOLEAN Native)
{
    INBV_LOGO_STATE *S = &g_Logo;
    LOADER_PARAMETER_FRAMEBUFFER FbInfo;
    VID_DISPLAY_INFO DisplayInfo;
    ULONG RedShift, GreenShift, BlueShift;
    ULONG RedMax, GreenMax, BlueMax, i, Root;

    RtlZeroMemory(S, sizeof(*S));
    S->Bar = *Bar;
    S->Native = Native;

    if (!Native)
    {
        if (InbvQueryDisplayInfo(&DisplayInfo) && DisplayInfo.CharacterWidth &&
            DisplayInfo.CharacterHeight && DisplayInfo.Width && DisplayInfo.Height)
        {
            g_Status.Width = DisplayInfo.Width;
            g_Status.CharWidth = DisplayInfo.CharacterWidth;
            g_Status.Height = DisplayInfo.CharacterHeight;
            g_Status.Top = Bar->Y + Bar->Height + max(DisplayInfo.Height / 40, 2UL);
            g_Status.Ready = g_Status.Top + g_Status.Height <= DisplayInfo.Height;
        }
        return TRUE;
    }

    if (!InbvGopQueryInfo(&FbInfo) || !InbvQueryDisplayInfo(&DisplayInfo) ||
        !Bar->Width || Bar->Width > MAXULONG / sizeof(ULONG))
        return FALSE;

    S->Row = ExAllocatePoolWithTag(NonPagedPool,
                                  (SIZE_T)Bar->Width * sizeof(ULONG),
                                  INBV_LOGO_POOL_TAG);
    if (!S->Row)
        return FALSE;

    RedShift = InbvMaskShift(FbInfo.RedMask);
    GreenShift = InbvMaskShift(FbInfo.GreenMask);
    BlueShift = InbvMaskShift(FbInfo.BlueMask);
    RedMax = InbvMaskMax(FbInfo.RedMask >> RedShift);
    GreenMax = InbvMaskMax(FbInfo.GreenMask >> GreenShift);
    BlueMax = InbvMaskMax(FbInfo.BlueMask >> BlueShift);
    S->TrackColor = InbvPackColor(FbInfo.RedMask, FbInfo.GreenMask, FbInfo.BlueMask,
                                 RedShift, GreenShift, BlueShift,
                                 RedMax, GreenMax, BlueMax, INBV_STARTUP_TRACK_GRAY, INBV_STARTUP_TRACK_GRAY, INBV_STARTUP_TRACK_GRAY);
    S->FillColor = InbvPackColor(FbInfo.RedMask, FbInfo.GreenMask, FbInfo.BlueMask,
                                RedShift, GreenShift, BlueShift,
                                RedMax, GreenMax, BlueMax, INBV_STARTUP_FILL_GRAY, INBV_STARTUP_FILL_GRAY, INBV_STARTUP_FILL_GRAY);

    if (DisplayInfo.PhysicalHeight && DisplayInfo.Height && DisplayInfo.Width &&
        DisplayInfo.CharacterWidth && DisplayInfo.CharacterHeight < DisplayInfo.Height)
    {
        ULONG BarBottom = (ULONG)(((ULONGLONG)(Bar->Y + Bar->Height) * DisplayInfo.Height) /
                                 DisplayInfo.PhysicalHeight);
        g_Status.Width = DisplayInfo.Width;
        g_Status.CharWidth = DisplayInfo.CharacterWidth;
        g_Status.Height = DisplayInfo.CharacterHeight;
        g_Status.Top = BarBottom + max(DisplayInfo.Height / 40, 2UL);
        if (g_Status.Top + g_Status.Height <= DisplayInfo.Height)
        {
            g_Status.PixelTop = (ULONG)(((ULONGLONG)g_Status.Top * DisplayInfo.PhysicalHeight) /
                                        DisplayInfo.Height);
            g_Status.PixelHeight = (ULONG)(((ULONGLONG)g_Status.Height * DisplayInfo.PhysicalHeight) /
                                           DisplayInfo.Height);
            g_Status.PixelWidth = DisplayInfo.PhysicalWidth;
            if (InbvStartupStatusBuffersFit(g_Status.PixelWidth, g_Status.PixelHeight,
                                            MAXULONG_PTR))
            {
                g_Status.Coverage = ExAllocatePoolWithTag(NonPagedPool,
                    (SIZE_T)g_Status.PixelWidth * g_Status.PixelHeight, INBV_LOGO_POOL_TAG);
                g_Status.Row = ExAllocatePoolWithTag(NonPagedPool,
                    (SIZE_T)g_Status.PixelWidth * sizeof(ULONG), INBV_LOGO_POOL_TAG);
                if (!g_Status.Coverage || !g_Status.Row)
                    InbvGopStatusFree(g_Status.Coverage, g_Status.Row);
            }
            for (i = 0; i < RTL_NUMBER_OF(g_Status.Lut); ++i)
            {
                for (Root = 0; (Root + 1) * (Root + 1) <= i * 255; Root++);
                if (i * 255 - Root * Root > Root)
                    Root++;
                g_Status.Lut[i] = InbvPackColor(FbInfo.RedMask, FbInfo.GreenMask,
                    FbInfo.BlueMask, RedShift, GreenShift, BlueShift,
                    RedMax, GreenMax, BlueMax, (UCHAR)(INBV_LOGO_RED * Root / 255),
                    (UCHAR)(INBV_LOGO_GREEN * Root / 255), (UCHAR)(INBV_LOGO_BLUE * Root / 255));
            }
            g_Status.Ready = TRUE;
        }
    }
    return TRUE;
}

CODE_SEG("INIT")
static VOID
InbvGopLogoStart(
    _In_ const INBV_STARTUP_RECT *Bar,
    _In_ BOOLEAN Native)
{
    HANDLE Thread;
    OBJECT_ATTRIBUTES ObjAttr;

    if (g_LogoReady)
        return;

    if (!InbvGopLogoSetup(Bar, Native))
        return;

    KeInitializeEvent(&g_LogoStop, NotificationEvent, FALSE);
    KeInitializeEvent(&g_LogoDone, NotificationEvent, FALSE);
    g_LogoReady = TRUE;
    InbvGopLogoBlit((ULONG)ReadNoFence(&g_LogoTarget));

    InitializeObjectAttributes(&ObjAttr, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(PsCreateSystemThread(&Thread, 0, &ObjAttr, NULL, NULL,
                                        InbvGopLogoThread, NULL)))
    {
        ZwClose(Thread);
    }
    else
    {
        InbvGopLogoResetState();
        InbvGopClearStatus();
        g_LogoReady = FALSE;
    }
}

VOID
NTAPI
InbvIndicateProgress(VOID)
{
    LONG Old, New;

    do
    {
        Old = ReadNoFence(&g_LogoTarget);
        New = Old + (INBV_LOGO_PROGRESS_CEILING - Old) / INBV_LOGO_PROGRESS_SHARE;
        if (New <= Old)
            return;
    } while (InterlockedCompareExchange(&g_LogoTarget, New, Old) != Old);
}

VOID
NTAPI
InbvGopLogoComplete(VOID)
{
    InterlockedExchange(&g_LogoTarget, INBV_LOGO_PROGRESS_MAX);
}

VOID
NTAPI
InbvGopLogoStop(VOID)
{
    if (!g_LogoReady)
        return;

    KeSetEvent(&g_LogoStop, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&g_LogoDone, Executive, KernelMode, FALSE, NULL);
    g_LogoReady = FALSE;
}

BOOLEAN
NTAPI
InbvGopDisplayStatus(
    _In_ PCSTR String)
{
    CHAR Line[128];
    SIZE_T Start, End, Length, MaxChars;
    ULONG Left, x, y;

    if (!g_Status.Ready)
        return FALSE;

    End = strlen(String);
    while (End != 0 && (String[End - 1] == '\r' || String[End - 1] == '\n' || String[End - 1] == ' '))
        End--;
    Start = End;
    while (Start != 0 && String[Start - 1] != '\r' && String[Start - 1] != '\n')
        Start--;
    while (Start < End && String[Start] == ' ')
        Start++;

    MaxChars = g_Status.Width / g_Status.CharWidth;
    MaxChars = (MaxChars > 2) ? (MaxChars - 2) : 0;
    if (MaxChars >= sizeof(Line))
        MaxChars = sizeof(Line) - 1;
    Length = End - Start;
    if (Length > MaxChars)
        Length = MaxChars;
    if (Length == 0)
        return TRUE;
    RtlCopyMemory(Line, String + Start, Length);
    Line[Length] = '\0';

    InbvAcquireLock();
    if (g_Status.Ready &&
        InbvIsBootDriverInstalled() &&
        InbvGetDisplayState() == INBV_DISPLAY_STATE_OWNED)
    {
        if (g_Status.Coverage &&
            VidRenderStatusText(Line, g_Status.Coverage, g_Status.PixelWidth, g_Status.PixelHeight))
        {
            for (y = 0; y < g_Status.PixelHeight; y++)
            {
                const UCHAR *Source = g_Status.Coverage + (SIZE_T)y * g_Status.PixelWidth;

                for (x = 0; x < g_Status.PixelWidth; x++)
                    g_Status.Row[x] = g_Status.Lut[Source[x]];
                VidBufferToScreenBlt((PUCHAR)g_Status.Row,
                                     0,
                                     g_Status.PixelTop + y,
                                     g_Status.PixelWidth,
                                     1,
                                     g_Status.PixelWidth * sizeof(ULONG));
            }
        }
        else
        {
            InbvGopFillStatusBand();
            Left = (g_Status.Width - (ULONG)Length * g_Status.CharWidth + g_Status.CharWidth) /
                   (2 * g_Status.CharWidth) * g_Status.CharWidth;
            VidSetScrollRegion(Left,
                               g_Status.Top,
                               min(Left + ((ULONG)Length + 1) * g_Status.CharWidth, g_Status.Width) - 1,
                               g_Status.Top + g_Status.Height - 1);
            VidDisplayString(Line);
        }
    }
    InbvReleaseLock();
    return TRUE;
}

VOID
NTAPI
InbvGopEraseStatus(VOID)
{
    if (!g_Status.Ready)
        return;

    InbvAcquireLock();
    if (g_Status.Ready &&
        InbvIsBootDriverInstalled() &&
        InbvGetDisplayState() == INBV_DISPLAY_STATE_OWNED)
    {
        InbvGopFillStatusBand();
    }
    InbvReleaseLock();
}

VOID
NTAPI
InbvGopClearStatus(VOID)
{
    PUCHAR Coverage;
    PULONG Row;

    if (!g_Status.Ready)
        return;

    InbvAcquireLock();
    if (InbvIsBootDriverInstalled() && InbvGetDisplayState() == INBV_DISPLAY_STATE_OWNED)
        InbvGopFillStatusBand();
    g_Status.Ready = FALSE;
    Coverage = g_Status.Coverage;
    Row = g_Status.Row;
    InbvReleaseLock();

    InbvGopStatusFree(Coverage, Row);
}

static VOID
NTAPI
InbvGopDisplayFilter(
    _Inout_ PCSTR *String)
{
    InbvGopDisplayStatus(*String);
    *String = "";
}

typedef struct _INBV_GOP_RGB
{
    ULONG Red;
    ULONG Green;
    ULONG Blue;
} INBV_GOP_RGB, *PINBV_GOP_RGB;

static UCHAR
InbvGopExtractChannel(ULONG Pixel, ULONG Mask)
{
    ULONG Shift;
    ULONG MaxValue;
    ULONG Value;

    if (!Mask)
        return 0;

    Shift = InbvMaskShift(Mask);
    MaxValue = InbvMaskMax(Mask >> Shift);
    if (!MaxValue)
        return 0;

    Value = (Pixel & Mask) >> Shift;
    return (UCHAR)(((ULONGLONG)Value * 255 + MaxValue / 2) / MaxValue);
}

static PULONG InbvBootScreen;
static ULONG InbvBootScreenWidth;
static ULONG InbvBootScreenHeight;
static EX_PUSH_LOCK InbvBootScreenLock;

static
PULONG
InbvTakeBootScreen(VOID)
{
    PULONG Pixels;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&InbvBootScreenLock);
    Pixels = InterlockedExchangePointer((PVOID *)&InbvBootScreen, NULL);
    ExReleasePushLockExclusive(&InbvBootScreenLock);
    KeLeaveCriticalRegion();
    return Pixels;
}

static
BOOLEAN
InbvGopScreenReadable(
    _Out_ PLOADER_PARAMETER_FRAMEBUFFER FbInfo,
    _Out_ PVID_DISPLAY_INFO DisplayInfo)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL ||
        !InbvIsBootDriverInstalled() ||
        InbvGetDisplayState() != INBV_DISPLAY_STATE_OWNED ||
        !InbvGetGopFrameBufferInfo(FbInfo) ||
        !FbInfo->RedMask || !FbInfo->GreenMask || !FbInfo->BlueMask)
    {
        return FALSE;
    }

    InbvQueryDisplayInfo(DisplayInfo);
    return DisplayInfo->PhysicalWidth && DisplayInfo->PhysicalHeight &&
           DisplayInfo->PhysicalWidth <= MAXULONG / sizeof(ULONG) / DisplayInfo->PhysicalHeight;
}

BOOLEAN
NTAPI
InbvGopCaptureScreen(VOID)
{
    LOADER_PARAMETER_FRAMEBUFFER FbInfo;
    VID_DISPLAY_INFO DisplayInfo;
    PULONG Pixels;
    SIZE_T Count, i;

    if (InbvBootScreen)
        return TRUE;
    if (!InbvGopScreenReadable(&FbInfo, &DisplayInfo))
        return FALSE;

    Count = (SIZE_T)DisplayInfo.PhysicalWidth * DisplayInfo.PhysicalHeight;
    Pixels = ExAllocatePoolWithTag(PagedPool, Count * sizeof(ULONG), INBV_LOGO_POOL_TAG);
    if (!Pixels)
        return FALSE;

    VidScreenToBufferBlt((PUCHAR)Pixels,
                         0,
                         0,
                         DisplayInfo.PhysicalWidth,
                         DisplayInfo.PhysicalHeight,
                         DisplayInfo.PhysicalWidth * sizeof(ULONG));

    if (FbInfo.RedMask == 0x00FF0000 && FbInfo.GreenMask == 0x0000FF00 && FbInfo.BlueMask == 0x000000FF)
    {
        for (i = 0; i < Count; i++)
            Pixels[i] &= 0x00FFFFFF;
    }
    else
    {
        for (i = 0; i < Count; i++)
        {
            ULONG Pixel = Pixels[i];

            Pixels[i] = ((ULONG)InbvGopExtractChannel(Pixel, FbInfo.RedMask) << 16) |
                        ((ULONG)InbvGopExtractChannel(Pixel, FbInfo.GreenMask) << 8) |
                        (ULONG)InbvGopExtractChannel(Pixel, FbInfo.BlueMask);
        }
    }

    InbvBootScreenWidth = DisplayInfo.PhysicalWidth;
    InbvBootScreenHeight = DisplayInfo.PhysicalHeight;
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&InbvBootScreenLock);
    InterlockedExchangePointer((PVOID *)&InbvBootScreen, Pixels);
    ExReleasePushLockExclusive(&InbvBootScreenLock);
    KeLeaveCriticalRegion();
    return TRUE;
}

NTSTATUS
NTAPI
InbvQueryBootScreen(
    _Out_writes_bytes_opt_(*Height * Stride) PVOID Bits,
    _In_ LONG Stride,
    _Inout_ PULONG Width,
    _Inout_ PULONG Height)
{
    LOADER_PARAMETER_FRAMEBUFFER FbInfo;
    VID_DISPLAY_INFO DisplayInfo;
    PULONG Pixels;
    ULONG y;

    if (!Width || !Height)
        return STATUS_INVALID_PARAMETER;

    if (!Bits)
    {
        if (InbvBootScreen)
        {
            *Width = InbvBootScreenWidth;
            *Height = InbvBootScreenHeight;
        }
        else if (InbvGopScreenReadable(&FbInfo, &DisplayInfo))
        {
            *Width = DisplayInfo.PhysicalWidth;
            *Height = DisplayInfo.PhysicalHeight;
        }
        else
        {
            return STATUS_NOT_FOUND;
        }
        return STATUS_BUFFER_TOO_SMALL;
    }

    if (!InbvGopCaptureScreen())
        return STATUS_NOT_FOUND;

    if (*Width != InbvBootScreenWidth ||
        *Height != InbvBootScreenHeight ||
        (ULONG)((Stride < 0) ? -Stride : Stride) < InbvBootScreenWidth * sizeof(ULONG))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Pixels = InbvTakeBootScreen();
    if (!Pixels)
        return STATUS_NOT_FOUND;

    for (y = 0; y < InbvBootScreenHeight; y++)
    {
        RtlCopyMemory((PUCHAR)Bits + (LONG_PTR)y * Stride,
                      Pixels + (SIZE_T)y * InbvBootScreenWidth,
                      InbvBootScreenWidth * sizeof(ULONG));
    }
    ExFreePoolWithTag(Pixels, INBV_LOGO_POOL_TAG);
    return STATUS_SUCCESS;
}

VOID
NTAPI
InbvDiscardBootScreen(VOID)
{
    PVOID Pixels = InbvTakeBootScreen();

    if (Pixels)
        ExFreePoolWithTag(Pixels, INBV_LOGO_POOL_TAG);
}

NTSTATUS
NTAPI
InbvCopyBootScreen(
    _Out_writes_bytes_(Height * Stride) PVOID Bits,
    _In_ LONG Stride,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    NTSTATUS Status = STATUS_NOT_FOUND;
    ULONG y;

    if (!Bits)
        return STATUS_INVALID_PARAMETER;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&InbvBootScreenLock);
    if (InbvBootScreen)
    {
        if (Width != InbvBootScreenWidth ||
            Height != InbvBootScreenHeight ||
            (ULONG)((Stride < 0) ? -Stride : Stride) < InbvBootScreenWidth * sizeof(ULONG))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            for (y = 0; y < InbvBootScreenHeight; y++)
            {
                RtlCopyMemory((PUCHAR)Bits + (LONG_PTR)y * Stride,
                              InbvBootScreen + (SIZE_T)y * InbvBootScreenWidth,
                              InbvBootScreenWidth * sizeof(ULONG));
            }
            Status = STATUS_SUCCESS;
        }
    }
    ExReleasePushLockShared(&InbvBootScreenLock);
    KeLeaveCriticalRegion();
    return Status;
}

static VOID
InbvGopReadWordmarkPixel(
    _In_reads_bytes_(Stride * SrcHeight) const UCHAR *Bits,
    ULONG Stride,
    ULONG BitCount,
    BOOLEAN TopDown,
    ULONG SrcHeight,
    ULONG X,
    ULONG Y,
    _In_reads_opt_(PaletteCount) const RGBQUAD *Palette,
    ULONG PaletteCount,
    ULONG RedMask,
    ULONG GreenMask,
    ULONG BlueMask,
    ULONG AlphaMask,
    _Out_ PINBV_GOP_RGB Color)
{
    const UCHAR *Row;

    Row = Bits + (SIZE_T)(TopDown ? Y : (SrcHeight - 1 - Y)) * Stride;
    if (BitCount == 4)
    {
        UCHAR Value = Row[X / 2];
        ULONG Index = (X & 1) ? (Value & 0x0f) : (Value >> 4);

        if (Index >= PaletteCount)
            Index = 0;

        Color->Red = Palette[Index].rgbRed;
        Color->Green = Palette[Index].rgbGreen;
        Color->Blue = Palette[Index].rgbBlue;
    }
    else
    {
        ULONG Pixel;
        ULONG Alpha = 255;

        RtlCopyMemory(&Pixel, Row + (SIZE_T)X * sizeof(Pixel), sizeof(Pixel));
        Color->Red = InbvGopExtractChannel(Pixel, RedMask);
        Color->Green = InbvGopExtractChannel(Pixel, GreenMask);
        Color->Blue = InbvGopExtractChannel(Pixel, BlueMask);

        if (AlphaMask)
            Alpha = InbvGopExtractChannel(Pixel, AlphaMask);

        /* The boot background is black, so premultiply transparent pixels. */
        Color->Red = (Color->Red * Alpha + 127) / 255;
        Color->Green = (Color->Green * Alpha + 127) / 255;
        Color->Blue = (Color->Blue * Alpha + 127) / 255;
    }
}

static
BOOLEAN
InbvGopDrawWordmark(
    _In_ ULONG ScreenWidth,
    _In_ ULONG ScreenHeight,
    _In_ const INBV_GOP_RECT *WordmarkRectOverride)
{
    PUCHAR Bitmap;
    PBITMAPINFOHEADER Header;
    ULONG SrcWidth, SrcHeight, SrcDelta;
    INBV_GOP_RECT WordmarkRect;
    ULONG DstWidth, DstHeight, DestX, DestY;
    BOOLEAN TopDown = FALSE;
    PUCHAR Bits;
    LPRGBQUAD Palette = NULL;
    ULONG PaletteCount = 0;
    ULONG SourceRedMask = 0x00ff0000;
    ULONG SourceGreenMask = 0x0000ff00;
    ULONG SourceBlueMask = 0x000000ff;
    ULONG SourceAlphaMask = 0;

    LOADER_PARAMETER_FRAMEBUFFER FbInfo;
    ULONG RedMask = 0, GreenMask = 0, BlueMask = 0;
    ULONG RedShift = 0, GreenShift = 0, BlueShift = 0;
    ULONG RedMax = 0, GreenMax = 0, BlueMax = 0;

    Bitmap = InbvGetResourceAddress(IDB_GOP_LOGO);
    Header = (PBITMAPINFOHEADER)Bitmap;
    if (!InbvGopValidateWordmarkHeader(Header))
        return FALSE;

    SrcWidth = (ULONG)Header->biWidth;
    SrcHeight = (Header->biHeight < 0) ? (ULONG)(-Header->biHeight) : (ULONG)Header->biHeight;
    TopDown = (Header->biHeight < 0);
    if (!SrcWidth || !SrcHeight)
        return FALSE;

    if (!InbvGopQueryInfo(&FbInfo))
        return FALSE;

    WordmarkRect = *WordmarkRectOverride;

    DstWidth = WordmarkRect.Width;
    DstHeight = WordmarkRect.Height;
    DestX = WordmarkRect.X;
    DestY = WordmarkRect.Y;

    if (!DstWidth || !DstHeight || DestX >= ScreenWidth || DestY >= ScreenHeight)
    {
        return FALSE;
    }

    DstWidth = min(DstWidth, ScreenWidth - DestX);
    DstHeight = min(DstHeight, ScreenHeight - DestY);

    RedMask = FbInfo.RedMask; GreenMask = FbInfo.GreenMask; BlueMask = FbInfo.BlueMask;
    RedShift = InbvMaskShift(RedMask); GreenShift = InbvMaskShift(GreenMask); BlueShift = InbvMaskShift(BlueMask);
    RedMax = InbvMaskMax(RedMask >> RedShift); GreenMax = InbvMaskMax(GreenMask >> GreenShift); BlueMax = InbvMaskMax(BlueMask >> BlueShift);

    Bits = Bitmap + Header->biSize;
    if (Header->biBitCount == 4)
    {
        PaletteCount = Header->biClrUsed ? min(Header->biClrUsed, 16UL) : 16;
        Palette = (LPRGBQUAD)Bits;
        Bits += PaletteCount * sizeof(*Palette);
    }
    else if (Header->biCompression == BI_BITFIELDS)
    {
        const ULONG *Masks = (const ULONG *)(Bitmap + sizeof(BITMAPINFOHEADER));

        SourceRedMask = Masks[0];
        SourceGreenMask = Masks[1];
        SourceBlueMask = Masks[2];

        /*
         * V4/V5 headers embed four masks after the common 40-byte header.
         * A 40-byte BITMAPINFOHEADER stores three masks immediately before
         * the pixel array instead.
         */
        if (Header->biSize >= sizeof(BITMAPINFOHEADER) + 4 * sizeof(ULONG))
            SourceAlphaMask = Masks[3];
        else
            Bits += 3 * sizeof(*Masks);

        if (!SourceRedMask || !SourceGreenMask || !SourceBlueMask)
            return FALSE;
    }

    SrcDelta = (ULONG)((((ULONGLONG)SrcWidth * Header->biBitCount + 31) / 32) * 4);
    if (!SrcDelta)
        return FALSE;

    for (ULONG dy = 0; dy < DstHeight; dy++)
    {
        ULONG sy = (ULONG)min((ULONGLONG)SrcHeight - 1,
                              ((ULONGLONG)dy * SrcHeight) / DstHeight);
        ULONG sy1 = (DstHeight < SrcHeight) ? min(sy + 1, SrcHeight - 1) : sy;

        static ULONG LineBuf[1024];
        ULONG produced = 0;
        while (produced < DstWidth)
        {
            ULONG toDo = min((ULONG)1024, DstWidth - produced);
            for (ULONG dx = 0; dx < toDo; dx++)
            {
                ULONG sx0 = (ULONG)min((ULONGLONG)SrcWidth - 1,
                                       ((ULONGLONG)(produced + dx) * SrcWidth) /
                                       DstWidth);
                ULONG sx1 = (DstWidth < SrcWidth) ? min(sx0 + 1, SrcWidth - 1) : sx0;
                INBV_GOP_RGB C00, C10, C01, C11;
                ULONG r, g, b;

                InbvGopReadWordmarkPixel(Bits, SrcDelta, Header->biBitCount,
                                         TopDown, SrcHeight, sx0, sy,
                                         Palette, PaletteCount,
                                         SourceRedMask, SourceGreenMask,
                                         SourceBlueMask, SourceAlphaMask, &C00);
                InbvGopReadWordmarkPixel(Bits, SrcDelta, Header->biBitCount,
                                         TopDown, SrcHeight, sx1, sy,
                                         Palette, PaletteCount,
                                         SourceRedMask, SourceGreenMask,
                                         SourceBlueMask, SourceAlphaMask, &C10);
                InbvGopReadWordmarkPixel(Bits, SrcDelta, Header->biBitCount,
                                         TopDown, SrcHeight, sx0, sy1,
                                         Palette, PaletteCount,
                                         SourceRedMask, SourceGreenMask,
                                         SourceBlueMask, SourceAlphaMask, &C01);
                InbvGopReadWordmarkPixel(Bits, SrcDelta, Header->biBitCount,
                                         TopDown, SrcHeight, sx1, sy1,
                                         Palette, PaletteCount,
                                         SourceRedMask, SourceGreenMask,
                                         SourceBlueMask, SourceAlphaMask, &C11);

                r = (C00.Red + C10.Red + C01.Red + C11.Red) / 4;
                g = (C00.Green + C10.Green + C01.Green + C11.Green) / 4;
                b = (C00.Blue + C10.Blue + C01.Blue + C11.Blue) / 4;

                LineBuf[dx] = InbvPackColor(RedMask,GreenMask,BlueMask,
                                             RedShift,GreenShift,BlueShift,
                                             RedMax,GreenMax,BlueMax,
                                             (UCHAR)r,(UCHAR)g,(UCHAR)b);
            }
            VidBufferToScreenBlt((PUCHAR)LineBuf,
                                 DestX + produced,
                                 DestY + dy,
                                 toDo,
                                 1,
                                 toDo * sizeof(ULONG));
            produced += toDo;
        }
    }

    return TRUE;
}

CODE_SEG("INIT")
VOID
NTAPI
InbvStartLegacyProgress(ULONG Width, ULONG Height, ULONG LogoBottom)
{
    INBV_STARTUP_RECT Bar;

    if (Height < 16 || Width < 4 || LogoBottom >= Height)
        return;
    Bar.Width = max(Width / 5, 1UL);
    Bar.Height = max(Height / 100, 2UL);
    Bar.X = (Width - Bar.Width) / 2;
    Bar.Y = LogoBottom + max(Height / 25, 2UL);
    if (Bar.Y > Height || Bar.Height > Height - Bar.Y)
        return;
    InbvInstallDisplayStringFilter(InbvGopDisplayFilter);
    InbvGopLogoStart(&Bar, FALSE);
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
InbvGopHandleBootBitmap(VOID)
{
    LOADER_PARAMETER_FRAMEBUFFER FbInfo;
    VID_DISPLAY_INFO DisplayInfo;
    PBITMAPINFOHEADER Header;
    INBV_STARTUP_RECT Logo, Bar;
    ULONG Width, Height;

    if (!InbvGopQueryInfo(&FbInfo) || !InbvQueryDisplayInfo(&DisplayInfo))
        return FALSE;

    Width = DisplayInfo.PhysicalWidth;
    Height = DisplayInfo.PhysicalHeight;
    Header = (PBITMAPINFOHEADER)InbvGetResourceAddress(IDB_GOP_LOGO);
    if (!InbvGopValidateWordmarkHeader(Header))
        return FALSE;

    if (!InbvStartupLayout(Width, Height,
            InbvGopScaleForDpi((ULONG)Header->biWidth, FbInfo.Dpi),
            InbvGopScaleForDpi((ULONG)(Header->biHeight < 0 ?
                -Header->biHeight : Header->biHeight), FbInfo.Dpi),
            &Logo, &Bar))
        return FALSE;

    InbvResetDisplay();
    InbvSolidColorFill(0, 0, DisplayInfo.Width - 1, DisplayInfo.Height - 1, BV_COLOR_BLACK);
    if (!InbvGopDrawWordmark(Width, Height, &Logo))
        return FALSE;
    InbvSetTextColor(BV_COLOR_WHITE);
    InbvInstallDisplayStringFilter(InbvGopDisplayFilter);
    InbvGopLogoStart(&Bar, TRUE);
    InbvEnableDisplayString(FALSE);
    return TRUE;
}
