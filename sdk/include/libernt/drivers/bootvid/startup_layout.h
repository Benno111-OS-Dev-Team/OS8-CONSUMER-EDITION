/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OS 8 startup layout and progress arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define INBV_STARTUP_PROGRESS_MAX 10000UL

typedef struct _INBV_STARTUP_RECT
{
    ULONG X, Y, Width, Height;
} INBV_STARTUP_RECT;

static inline BOOLEAN
InbvStartupLayout(ULONG Width, ULONG Height, ULONG LogoWidth, ULONG LogoHeight,
                  INBV_STARTUP_RECT *Logo, INBV_STARTUP_RECT *Bar)
{
    ULONG LimitWidth, LimitHeight, Gap;

    if (!Width || Height < 16 || !LogoWidth || !LogoHeight)
        return FALSE;

    LimitWidth = max(Width / 2, 1UL);
    LimitHeight = max(Height / 3, 1UL);
    if (LogoWidth > LimitWidth)
    {
        LogoHeight = max((ULONG)((ULONGLONG)LogoHeight * LimitWidth / LogoWidth), 1UL);
        LogoWidth = LimitWidth;
    }
    if (LogoHeight > LimitHeight)
    {
        LogoWidth = max((ULONG)((ULONGLONG)LogoWidth * LimitHeight / LogoHeight), 1UL);
        LogoHeight = LimitHeight;
    }
    Logo->Width = LogoWidth;
    Logo->Height = LogoHeight;
    Logo->X = (Width - LogoWidth) / 2;
    Logo->Y = (Height - LogoHeight) / 2;

    Bar->Width = min(Width, max(LogoWidth, Width / 5));
    Bar->Height = max(Height / 100, 2UL);
    Gap = max(Height / 25, 2UL);
    Bar->X = (Width - Bar->Width) / 2;
    Bar->Y = Logo->Y + LogoHeight + Gap;
    return Bar->Y <= Height && Bar->Height <= Height - Bar->Y;
}

static inline ULONG
InbvStartupFilledWidth(ULONG Width, ULONG Progress)
{
    return (ULONG)((ULONGLONG)Width * min(Progress, INBV_STARTUP_PROGRESS_MAX) /
                   INBV_STARTUP_PROGRESS_MAX);
}

static inline BOOLEAN
InbvStartupStatusBuffersFit(ULONG Width, ULONG Height, SIZE_T MaxSize)
{
    return Width && Height &&
           Height <= MaxSize / Width &&
           sizeof(ULONG) <= MaxSize / Width;
}
