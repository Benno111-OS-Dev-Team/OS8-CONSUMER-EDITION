/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the screen shows while the system comes up and goes down
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "inbvgop.h"
#include "logo.h"
#include <drivers/bootvid/startup_layout.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

static const CHAR InbvShutdownText[] =
    "\r\nIt is now safe to turn off your computer.\r\n";

/* PRIVATE FUNCTIONS **********************************************************/

/* How wide and how tall the bitmap in a resource is, if it is one we can draw */
static
BOOLEAN
InbvBitmapExtent(
    _In_ PUCHAR Bitmap,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    PBITMAPINFOHEADER Header = (PBITMAPINFOHEADER)Bitmap;

    *Width = 0;
    *Height = 0;

    if (Bitmap == NULL) return FALSE;
    if (Header->biSize < sizeof(BITMAPINFOHEADER)) return FALSE;
    if (Header->biWidth <= 0) return FALSE;

    *Width = (ULONG)Header->biWidth;

    *Height = (Header->biHeight < 0) ? (ULONG)(-Header->biHeight)
                                     : (ULONG)Header->biHeight;

    return *Height != 0;
}

/* Draws a bitmap resource with its centre on the point the caller names */
static
BOOLEAN
InbvDrawResourceCentered(
    _In_ ULONG ResourceNumber,
    _In_ ULONG CenterX,
    _In_ ULONG CenterY)
{
    PUCHAR Bitmap = InbvGetResourceAddress(ResourceNumber);
    ULONG Width;
    ULONG Height;
    ULONG Left;
    ULONG Top;

    if (!InbvBitmapExtent(Bitmap, &Width, &Height)) return FALSE;

    Left = (CenterX > Width / 2) ? (CenterX - Width / 2) : 0;
    Top = (CenterY > Height / 2) ? (CenterY - Height / 2) : 0;

    InbvBitBlt(Bitmap, Left, Top);
    return TRUE;
}

/* The legacy boot asset is a small, uncompressed 4-bit DIB. Resample its
 * indexed pixels without modifying the original resource used at shutdown. */
CODE_SEG("INIT")
static BOOLEAN
InbvDrawLegacyStartupLogo(ULONG Width, ULONG Height, PULONG LogoBottom)
{
    PBITMAPINFOHEADER Source = (PBITMAPINFOHEADER)InbvGetResourceAddress(IDB_LOGO_DEFAULT);
    PBITMAPINFOHEADER Target;
    INBV_STARTUP_RECT Logo, Bar;
    ULONG SrcWidth, SrcHeight, SrcStride, DstStride, X, Y, SX, SY, PaletteBytes;
    PUCHAR SrcBits, DstBits, SrcRow, DstRow;
    UCHAR Pixel;

    if (!InbvBitmapExtent((PUCHAR)Source, &SrcWidth, &SrcHeight) ||
        Source->biSize != sizeof(*Source) || Source->biBitCount != 4 ||
        Source->biCompression != 0 || Source->biWidth > 4096 ||
        SrcHeight > 4096 || Source->biHeight <= 0 ||
        (Source->biClrUsed && Source->biClrUsed != 16))
        return FALSE;
    if (!InbvStartupLayout(Width, Height, SrcWidth, SrcHeight, &Logo, &Bar))
        return FALSE;

    SrcStride = ((SrcWidth + 7) / 8) * 4;
    DstStride = ((Logo.Width + 7) / 8) * 4;
    PaletteBytes = 16 * sizeof(RGBQUAD);
    Target = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Target) + PaletteBytes +
                                   (SIZE_T)DstStride * Logo.Height, 'gLbI');
    if (!Target)
        return FALSE;
    RtlCopyMemory(Target, Source, sizeof(*Target) + PaletteBytes);
    Target->biWidth = Logo.Width;
    Target->biHeight = Logo.Height;
    Target->biSizeImage = DstStride * Logo.Height;
    SrcBits = (PUCHAR)Source + sizeof(*Source) + PaletteBytes;
    DstBits = (PUCHAR)Target + sizeof(*Target) + PaletteBytes;
    RtlZeroMemory(DstBits, Target->biSizeImage);

    for (Y = 0; Y < Logo.Height; ++Y)
    {
        SY = Y * SrcHeight / Logo.Height;
        SrcRow = SrcBits + (SIZE_T)SY * SrcStride;
        DstRow = DstBits + (SIZE_T)Y * DstStride;
        for (X = 0; X < Logo.Width; ++X)
        {
            SX = X * SrcWidth / Logo.Width;
            Pixel = (SrcRow[SX / 2] >> ((SX & 1) ? 0 : 4)) & 0xF;
            DstRow[X / 2] |= Pixel << ((X & 1) ? 0 : 4);
        }
    }

    InbvBitBlt((PUCHAR)Target, Logo.X, Logo.Y);
    ExFreePoolWithTag(Target, 'gLbI');
    *LogoBottom = Logo.Y + Logo.Height;
    return TRUE;
}

/* Draws a bitmap resource with its top left corner where the caller says */
static
BOOLEAN
InbvDrawResourceAt(
    _In_ ULONG ResourceNumber,
    _In_ ULONG Left,
    _In_ ULONG Top)
{
    PUCHAR Bitmap = InbvGetResourceAddress(ResourceNumber);
    ULONG Width;
    ULONG Height;

    if (!InbvBitmapExtent(Bitmap, &Width, &Height)) return FALSE;

    InbvBitBlt(Bitmap, Left, Top);
    return TRUE;
}

/* Takes the display, clears it and gives back what size it turned out to be */
static
BOOLEAN
InbvClaimScreen(
    _Out_ PVID_DISPLAY_INFO DisplayInfo)
{
    if (!InbvIsBootDriverInstalled()) return FALSE;

    if (InbvGetDisplayState() != INBV_DISPLAY_STATE_OWNED)
    {
        InbvAcquireDisplayOwnership();
    }

    if (!InbvQueryDisplayInfo(DisplayInfo)) return FALSE;
    if (DisplayInfo->Width == 0 || DisplayInfo->Height == 0) return FALSE;

    InbvResetDisplay();
    InbvSolidColorFill(0,
                       0,
                       DisplayInfo->Width - 1,
                       DisplayInfo->Height - 1,
                       BV_COLOR_BLACK);

    return TRUE;
}

/* PUBLIC FUNCTIONS ***********************************************************/

CODE_SEG("INIT")
VOID
NTAPI
DisplayBootBitmap(VOID)
{
    VID_DISPLAY_INFO DisplayInfo;
    ULONG LogoWidth, LogoHeight, LogoBottom;

    if (InbvGopHandleBootBitmap()) return;

    if (!InbvClaimScreen(&DisplayInfo)) return;

    InbvEnableDisplayString(FALSE);

    if (InbvDrawLegacyStartupLogo(DisplayInfo.Width, DisplayInfo.Height, &LogoBottom))
    {
        InbvStartLegacyProgress(DisplayInfo.Width, DisplayInfo.Height, LogoBottom);
    }
    else
    {
        if (!InbvDrawResourceCentered(IDB_LOGO_DEFAULT, DisplayInfo.Width / 2, DisplayInfo.Height / 3))
            InbvDrawResourceCentered(IDB_BOOT_SCREEN, DisplayInfo.Width / 2, DisplayInfo.Height / 3);
        if (InbvBitmapExtent(InbvGetResourceAddress(IDB_LOGO_DEFAULT), &LogoWidth, &LogoHeight) &&
            LogoHeight <= DisplayInfo.Height)
            InbvStartLegacyProgress(DisplayInfo.Width, DisplayInfo.Height, DisplayInfo.Height / 3 + LogoHeight / 2);
    }

    InbvSetTextColor(BV_COLOR_WHITE);
    InbvSetScrollRegion(0, 0, DisplayInfo.Width - 1, DisplayInfo.Height - 1);
}

CODE_SEG("INIT")
VOID
NTAPI
FinalizeBootLogo(VOID)
{
    InbvGopLogoComplete();
}

VOID
NTAPI
DisplayShutdownBitmap(VOID)
{
    VID_DISPLAY_INFO DisplayInfo;

    InbvGopLogoStop();

    if (!InbvClaimScreen(&DisplayInfo)) return;

    InbvEnableDisplayString(FALSE);

    if (DisplayInfo.Width == SCREEN_WIDTH && DisplayInfo.Height == SCREEN_HEIGHT)
    {
        InbvDrawResourceAt(IDB_LOGO_DEFAULT,
                           VID_SHUTDOWN_LOGO_LEFT,
                           VID_SHUTDOWN_LOGO_TOP);
        InbvDrawResourceAt(IDB_SHUTDOWN_MSG,
                           VID_SHUTDOWN_MSG_LEFT,
                           VID_SHUTDOWN_MSG_TOP);
        return;
    }

    InbvDrawResourceCentered(IDB_LOGO_DEFAULT,
                             DisplayInfo.Width / 2,
                             DisplayInfo.Height / 3);
    InbvDrawResourceCentered(IDB_SHUTDOWN_MSG,
                             DisplayInfo.Width / 2,
                             DisplayInfo.Height - DisplayInfo.Height / 4);
}

VOID
NTAPI
DisplayShutdownText(VOID)
{
    VID_DISPLAY_INFO DisplayInfo;

    InbvGopLogoStop();

    if (!InbvClaimScreen(&DisplayInfo)) return;

    InbvSetTextColor(BV_COLOR_WHITE);
    InbvSetScrollRegion(0, 0, DisplayInfo.Width - 1, DisplayInfo.Height - 1);
    InbvInstallDisplayStringFilter(NULL);
    InbvEnableDisplayString(TRUE);
    InbvDisplayString(InbvShutdownText);
}

/* EOF */
