/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Logo and concise status presentation during normal UEFI startup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <blefi.h>
#include <libernt/arm64/earlyfont.h>
#include <libernt/drivers/bootvid/startup_layout.h>
#include "bootui_startup_logo.h"

#define SPLASH_LOGO_WIDTH 216
#define SPLASH_LOGO_HEIGHT 180
#define SPLASH_MAX_CHARS 120

static EFI_GUID SplashGopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL SplashPixels[SPLASH_LOGO_WIDTH * SPLASH_LOGO_HEIGHT];
static BOOLEAN SplashReady;

BOOLEAN
FwBootSplashReset(VOID)
{
    BOOLEAN WasReady = SplashReady;
    SplashReady = FALSE;
    return WasReady;
}

static BOOLEAN
SplashFill(EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop, ULONG X, ULONG Y, ULONG W, ULONG H, UCHAR Gray)
{
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Color = {Gray, Gray, Gray, 0};
    return !EFI_ERROR(Gop->Blt(Gop, &Color, EfiBltVideoFill, 0, 0, X, Y, W, H, 0));
}

BOOLEAN
FwBootSplashWrite(_In_ PCSTR Text)
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop;
    INBV_STARTUP_RECT Logo, Bar;
    ULONG Width, Height, X, Y, Filled, TextTop, Count, TextWidth, C;
    PCSTR Message;
    UCHAR Gray, Character, Bits;

    if (BootServicesExitedFlag || !GlobalSystemTable || !GlobalSystemTable->BootServices ||
        EFI_ERROR(GlobalSystemTable->BootServices->LocateProtocol(&SplashGopGuid, NULL, (VOID**)&Gop)) ||
        !Gop || !Gop->Mode || !Gop->Mode->Info || !Gop->Blt)
        return FALSE;

    Width = Gop->Mode->Info->HorizontalResolution;
    Height = Gop->Mode->Info->VerticalResolution;
    if (!InbvStartupLayout(Width, Height, SPLASH_LOGO_WIDTH, SPLASH_LOGO_HEIGHT, &Logo, &Bar) ||
        Bar.Width > RTL_NUMBER_OF(SplashPixels))
        return FALSE;

    if (!SplashReady || *Text == '\f')
    {
        if (!SplashFill(Gop, 0, 0, Width, Height, 0))
            return FALSE;
        for (Y = 0; Y < Logo.Height; ++Y)
        {
            for (X = 0; X < Logo.Width; ++X)
            {
                const UCHAR* Source = bootui_startup_logo +
                    (((SIZE_T)Y * SPLASH_LOGO_HEIGHT / Logo.Height) * SPLASH_LOGO_WIDTH +
                     (SIZE_T)X * SPLASH_LOGO_WIDTH / Logo.Width) * 4;
                EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Pixel = &SplashPixels[Y * Logo.Width + X];
                Pixel->Red = (UCHAR)(Source[0] * Source[3] / 255);
                Pixel->Green = (UCHAR)(Source[1] * Source[3] / 255);
                Pixel->Blue = (UCHAR)(Source[2] * Source[3] / 255);
                Pixel->Reserved = 0;
            }
        }
        if (EFI_ERROR(Gop->Blt(Gop, SplashPixels, EfiBltBufferToVideo, 0, 0,
                               Logo.X, Logo.Y, Logo.Width, Logo.Height, 0)))
            return FALSE;
        SplashReady = TRUE;
    }

    Filled = InbvStartupFilledWidth(Bar.Width, min(FwBootPercent, 100UL) * 100);
    for (Y = 0; Y < Bar.Height; ++Y)
    {
        for (X = 0; X < Bar.Width; ++X)
        {
            Gray = InbvStartupRoundedPixel(Filled, Bar.Height, X, Y) ? INBV_STARTUP_FILL_GRAY :
                   InbvStartupRoundedPixel(Bar.Width, Bar.Height, X, Y) ? INBV_STARTUP_TRACK_GRAY : 0;
            SplashPixels[X].Red = SplashPixels[X].Green = SplashPixels[X].Blue = Gray;
            SplashPixels[X].Reserved = 0;
        }
        if (EFI_ERROR(Gop->Blt(Gop, SplashPixels, EfiBltBufferToVideo, 0, 0,
                               Bar.X, Bar.Y + Y, Bar.Width, 1, 0)))
            return FALSE;
    }

    TextTop = Bar.Y + Bar.Height + max(Height / 40, 4UL);
    if (TextTop >= Height || Height - TextTop < EARLY_FONT_HEIGHT)
        return TRUE;

    Message = FwAdvancedSetupMessages ? Text : FwBootPercent >= 25 && FwBootPercent < 75 ? "Loading files" : "Starting OS";
    if (*Message == '\f') ++Message;
    for (Count = 0; Count < min(SPLASH_MAX_CHARS, Width / EARLY_FONT_WIDTH) &&
                    Message[Count] && Message[Count] != '\r' && Message[Count] != '\n'; ++Count)
        ;
    if (!SplashFill(Gop, 0, TextTop, Width, EARLY_FONT_HEIGHT, 0) || Count == 0)
        return Count == 0;
    TextWidth = Count * EARLY_FONT_WIDTH;
    for (Y = 0; Y < EARLY_FONT_HEIGHT; ++Y)
    {
        for (C = 0; C < Count; ++C)
        {
            Character = (UCHAR)Message[C];
            if (Character < EARLY_FONT_FIRST_CHAR || Character > EARLY_FONT_LAST_CHAR)
                Character = '?';
            Bits = EarlyFont8x13[Character - EARLY_FONT_FIRST_CHAR][Y];
            for (X = 0; X < EARLY_FONT_WIDTH; ++X)
            {
                EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Pixel = &SplashPixels[Y * TextWidth + C * EARLY_FONT_WIDTH + X];
                Gray = (Bits & (0x80 >> X)) ? 224 : 0;
                Pixel->Red = Pixel->Green = Pixel->Blue = Gray;
                Pixel->Reserved = 0;
            }
        }
    }
    return !EFI_ERROR(Gop->Blt(Gop, SplashPixels, EfiBltBufferToVideo, 0, 0,
                               (Width - TextWidth) / 2, TextTop, TextWidth, EARLY_FONT_HEIGHT, 0));
}
