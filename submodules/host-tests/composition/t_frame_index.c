/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Frame surface index correctness and optional lookup benchmark
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef uint32_t ULONG;
typedef uint16_t USHORT;
typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define DWM_MAX_WINDOWS 2048

typedef struct
{
    ULONG SurfaceId, Generation, BaseGlobalShare, DxGlobalShare;
    unsigned char Metadata[768];
} DWM_WIN;

#include "base/system/dwm/viewprune.h"

static DWM_WIN Windows[DWM_MAX_WINDOWS];

static unsigned Reference(ULONG Count, ULONG Id, ULONG Generation, unsigned Flags)
{
    for (ULONG i = 0; i < Count; ++i)
        if (Windows[i].SurfaceId == Id &&
            (!(Flags & 1) || Windows[i].Generation == Generation) &&
            (!(Flags & 2) || Windows[i].BaseGlobalShare == 0) &&
            (!(Flags & 4) || Windows[i].DxGlobalShare != 0))
            return i;
    return DWM_MAX_WINDOWS;
}

static void Populate(ULONG Count)
{
    for (ULONG i = 0; i < Count; ++i)
    {
        Windows[i].SurfaceId = (i * 13 + 19) % (Count + 11);
        Windows[i].Generation = i % 9;
        Windows[i].BaseGlobalShare = i % 3 == 0;
        Windows[i].DxGlobalShare = i % 4 == 0;
        if (i % 7 == 0 && i) Windows[i].SurfaceId = Windows[i - 1].SurfaceId;
    }
}

#ifndef FRAME_INDEX_BASELINE
static void Test(void)
{
    DWM_FRAME_INDEX Index;
    const ULONG Sizes[] = {0, 1, 16, 17, 64, 511, DWM_MAX_WINDOWS};
    for (ULONG n = 0; n < sizeof(Sizes) / sizeof(*Sizes); ++n)
    {
        ULONG Count = Sizes[n];
        Populate(Count);
        DwmFrameIndexInit(&Index, Windows, Count);
        for (ULONG Id = 0; Id < Count + 30; ++Id)
            for (ULONG Generation = 0; Generation < 10; ++Generation)
                for (ULONG Flags = 0; Flags < 8; ++Flags)
                    assert(DwmFrameIndexFind(&Index, Id, Generation, Flags) == Reference(Count, Id, Generation, Flags));
    }
    Windows[0].SurfaceId = (ULONG)-1;
    Windows[0].DxGlobalShare = 1;
    DwmFrameIndexInit(&Index, Windows, 1);
    assert(DwmFrameIndexHasSurface(&Index, (ULONG)-1, FALSE));
    assert(DwmFrameIndexHasSurface(&Index, (ULONG)-1, TRUE));
    DwmFrameIndexInit(&Index, Windows, 0);
    assert(DwmFrameIndexHasSurface(&Index, (ULONG)-1, FALSE));
    assert(!DwmFrameIndexHasSurface(&Index, (ULONG)-1, TRUE));
    DwmFrameIndexInit(&Index, NULL, 1);
    assert(DwmFrameIndexFind(&Index, 0, 0, 0) == DWM_MAX_WINDOWS);
    DwmFrameIndexInit(&Index, Windows, DWM_MAX_WINDOWS + 1);
    assert(DwmFrameIndexFind(&Index, 0, 0, 0) == DWM_MAX_WINDOWS);
    puts("DWM frame index regression checks passed");
}
#endif

static void Benchmark(ULONG Count, ULONG Repeats)
{
    Populate(Count);
    volatile unsigned Sum = 0;
    clock_t Start = clock();
    for (ULONG r = 0; r < Repeats; ++r)
    {
#ifndef FRAME_INDEX_BASELINE
        DWM_FRAME_INDEX Index;
        DwmFrameIndexInit(&Index, Windows, Count);
#endif
        for (ULONG i = 0; i < Count; ++i)
        {
#ifdef FRAME_INDEX_BASELINE
            Sum += Reference(Count, Windows[i].SurfaceId, Windows[i].Generation, 3) != DWM_MAX_WINDOWS;
#else
            Sum += DwmFrameIndexFind(&Index, Windows[i].SurfaceId, Windows[i].Generation, 3) != DWM_MAX_WINDOWS;
#endif
        }
    }
    printf("%u windows: %.6f s checksum %u\n", Count, (double)(clock() - Start) / CLOCKS_PER_SEC, Sum);
}

int main(int argc, char **argv)
{
#ifndef FRAME_INDEX_BASELINE
    if (argc == 1) { Test(); return 0; }
#endif
    (void)argc;
    (void)argv;
    Benchmark(8, 200000);
    Benchmark(128, 3000);
    Benchmark(1024, 150);
    return 0;
}
