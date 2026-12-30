/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-frame surface index for compositor cache lookups
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <string.h>

#define DWM_FRAME_MATCH_GENERATION 1
#define DWM_FRAME_MATCH_GDI        2
#define DWM_FRAME_MATCH_CLIENT     4
#define DWM_FRAME_INDEX_CAPACITY (DWM_MAX_WINDOWS * 2)

typedef struct _DWM_FRAME_INDEX
{
    const DWM_WIN *Windows;
    ULONG Count, Mask;
    USHORT Slots[DWM_FRAME_INDEX_CAPACITY];
} DWM_FRAME_INDEX;

static inline ULONG
DwmFrameIndexHash(ULONG Id)
{
    Id ^= Id >> 16;
    Id *= 0x7feb352du;
    Id ^= Id >> 15;
    return Id;
}

static inline void
DwmFrameIndexInit(DWM_FRAME_INDEX *Index, const DWM_WIN *Windows, ULONG Count)
{
    ULONG Size = 1, i;

    Index->Windows = Windows;
    Index->Count = Windows && Count <= DWM_MAX_WINDOWS ? Count : 0;
    Index->Mask = 0;
    if (Index->Count <= 16)
        return;

    while (Size < Index->Count * 2)
        Size *= 2;
    Index->Mask = Size - 1;
    memset(Index->Slots, 0, Size * sizeof(Index->Slots[0]));
    for (i = 0; i < Index->Count; ++i)
    {
        ULONG Slot = DwmFrameIndexHash(Windows[i].SurfaceId) & Index->Mask;
        while (Index->Slots[Slot] != 0)
            Slot = (Slot + 1) & Index->Mask;
        Index->Slots[Slot] = (USHORT)(i + 1);
    }
}

static inline BOOL
DwmFrameIndexMatches(const DWM_WIN *Window, ULONG SurfaceId, ULONG Generation, ULONG Flags)
{
    return Window->SurfaceId == SurfaceId &&
           (!(Flags & DWM_FRAME_MATCH_GENERATION) || Window->Generation == Generation) &&
           (!(Flags & DWM_FRAME_MATCH_GDI) || Window->BaseGlobalShare == 0) &&
           (!(Flags & DWM_FRAME_MATCH_CLIENT) || Window->DxGlobalShare != 0);
}

static inline ULONG
DwmFrameIndexFind(const DWM_FRAME_INDEX *Index, ULONG SurfaceId, ULONG Generation, ULONG Flags)
{
    ULONG i;

    if (!Index->Mask)
    {
        for (i = 0; i < Index->Count; ++i)
            if (DwmFrameIndexMatches(&Index->Windows[i], SurfaceId, Generation, Flags))
                return i;
    }
    else
    {
        ULONG Slot = DwmFrameIndexHash(SurfaceId) & Index->Mask;
        while (Index->Slots[Slot] != 0)
        {
            i = Index->Slots[Slot] - 1;
            if (DwmFrameIndexMatches(&Index->Windows[i], SurfaceId, Generation, Flags))
                return i;
            Slot = (Slot + 1) & Index->Mask;
        }
    }

    return DWM_MAX_WINDOWS;
}

static inline BOOL
DwmFrameIndexHasSurface(const DWM_FRAME_INDEX *Index, ULONG SurfaceId, BOOL Client)
{
    if (SurfaceId == (ULONG)-1 && !Client)
        return TRUE;
    return DwmFrameIndexFind(Index, SurfaceId, 0, Client ? DWM_FRAME_MATCH_CLIENT : 0) != DWM_MAX_WINDOWS;
}
