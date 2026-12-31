/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local preboot progress independent of firmware text output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <blefi.h>
#include <libernt/arm64/earlyfont.h>

#define BOOT_SCREEN_COLUMNS 160
#define BOOT_SCREEN_ROW_HEIGHT 16

static EFI_GUID BootScreenGopGuid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
static EFI_GRAPHICS_OUTPUT_BLT_PIXEL BootScreenPixels[BOOT_SCREEN_COLUMNS * EARLY_FONT_WIDTH * BOOT_SCREEN_ROW_HEIGHT];
static CHAR BootScreenLine[BOOT_SCREEN_COLUMNS];
static ULONG BootScreenColumn, BootScreenRow;
static BOOLEAN BootScreenStarted;

static BOOLEAN
BootScreenDrawLine(
    _In_ EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop,
    _In_ ULONG Columns)
{
    ULONG X, Y, C, Width = Columns * EARLY_FONT_WIDTH;
    UCHAR Character, Bits;

    for (Y = 0; Y < BOOT_SCREEN_ROW_HEIGHT; ++Y)
    {
        for (C = 0; C < Columns; ++C)
        {
            Character = (UCHAR)BootScreenLine[C];
            if (Character < EARLY_FONT_FIRST_CHAR || Character > EARLY_FONT_LAST_CHAR)
                Character = ' ';
            Bits = Y < EARLY_FONT_HEIGHT ? EarlyFont8x13[Character - EARLY_FONT_FIRST_CHAR][Y] : 0;
            for (X = 0; X < EARLY_FONT_WIDTH; ++X)
            {
                EFI_GRAPHICS_OUTPUT_BLT_PIXEL* Pixel = &BootScreenPixels[Y * Width + C * EARLY_FONT_WIDTH + X];
                Pixel->Blue = Pixel->Green = Pixel->Red = (Bits & (0x80 >> X)) ? 255 : 0;
                Pixel->Reserved = 0;
            }
        }
    }

    return !EFI_ERROR(Gop->Blt(Gop, BootScreenPixels, EfiBltBufferToVideo,
                              0, 0, 0, BootScreenRow * BOOT_SCREEN_ROW_HEIGHT,
                              Width, BOOT_SCREEN_ROW_HEIGHT, Width * sizeof(BootScreenPixels[0])));
}

BOOLEAN
FwBootScreenWrite(
    _In_ PCSTR Text)
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL* Gop;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = {0};
    ULONG Width, Height, Columns, Rows;

    if (BootServicesExitedFlag || !GlobalSystemTable ||
        EFI_ERROR(GlobalSystemTable->BootServices->LocateProtocol(&BootScreenGopGuid, NULL, (VOID**)&Gop)) ||
        !Gop || !Gop->Mode || !Gop->Mode->Info || !Gop->Blt)
        return FALSE;

    Width = Gop->Mode->Info->HorizontalResolution;
    Height = Gop->Mode->Info->VerticalResolution;
    Columns = Width / EARLY_FONT_WIDTH;
    if (Columns > BOOT_SCREEN_COLUMNS)
        Columns = BOOT_SCREEN_COLUMNS;
    Rows = Height / BOOT_SCREEN_ROW_HEIGHT;
    if (Columns == 0 || Rows < 2)
        return FALSE;

    if (!BootScreenStarted || *Text == '\f' || BootScreenRow >= Rows || BootScreenColumn > Columns)
    {
        if (EFI_ERROR(Gop->Blt(Gop, &Black, EfiBltVideoFill, 0, 0, 0, 0, Width, Height, 0)))
            return FALSE;
        BootScreenColumn = BootScreenRow = 0;
        RtlZeroMemory(BootScreenLine, sizeof(BootScreenLine));
        BootScreenStarted = TRUE;
    }

    for (; *Text; ++Text)
    {
        if (*Text == '\f')
            continue;
        if (*Text == '\r' && Text[1] == '\n')
            continue;
        if (*Text == '\r')
        {
            BootScreenColumn = 0;
            RtlZeroMemory(BootScreenLine, sizeof(BootScreenLine));
            continue;
        }
        if (*Text == '\n' || BootScreenColumn == Columns)
        {
            if (!BootScreenDrawLine(Gop, Columns))
                return FALSE;
            BootScreenColumn = 0;
            RtlZeroMemory(BootScreenLine, sizeof(BootScreenLine));
            if (++BootScreenRow == Rows)
            {
                if (EFI_ERROR(Gop->Blt(Gop, NULL, EfiBltVideoToVideo,
                                      0, BOOT_SCREEN_ROW_HEIGHT, 0, 0, Width,
                                      (Rows - 1) * BOOT_SCREEN_ROW_HEIGHT, 0)))
                    return FALSE;
                --BootScreenRow;
            }
            if (*Text == '\n')
                continue;
        }
        BootScreenLine[BootScreenColumn++] = *Text;
    }

    return BootScreenDrawLine(Gop, Columns);
}
