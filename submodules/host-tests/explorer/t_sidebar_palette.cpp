/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sidebar palette refresh and allocation-free repaint regression
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <cassert>
#include <cstdint>
#include <cstdio>

using BOOL = int;
using COLORREF = uint32_t;
using INT = int;
using UINT = unsigned;
using VOID = void;
using HDC = void *;
using HBRUSH = unsigned;
struct RECT { int left, top, right, bottom; };
struct HIGHCONTRASTW { unsigned cbSize, dwFlags; };
#define TRUE 1
#define FALSE 0
#define RGB(r,g,b) ((r) | ((g) << 8) | ((b) << 16))
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
#define COLOR_WINDOW 1
#define COLOR_BTNFACE 2
#define COLOR_HIGHLIGHT 3
#define COLOR_WINDOWTEXT 4
#define SPI_GETHIGHCONTRAST 1
#define HCF_HIGHCONTRASTON 1

struct SIDEBAR_STATE
{
    COLORREF Colors[8];
    HBRUSH Brushes[8];
};

static unsigned Queries, Allocations, Deletions, Fills;
static BOOL HighContrast;

static BOOL SystemParametersInfoW(UINT, UINT, HIGHCONTRASTW *Contrast, UINT)
{
    ++Queries;
    Contrast->dwFlags = HighContrast ? HCF_HIGHCONTRASTON : 0;
    return TRUE;
}

static COLORREF GetSysColor(INT Index) { return 100 + Index; }
static HBRUSH CreateSolidBrush(COLORREF) { return ++Allocations; }
static BOOL DeleteObject(HBRUSH Brush) { assert(Brush); ++Deletions; return TRUE; }
static int FillRect(HDC, const RECT *, HBRUSH Brush) { assert(Brush); ++Fills; return 1; }

#include "sidebar_palette.inc"

int main()
{
    SIDEBAR_STATE State = {};
    RECT Rect = {0, 0, 10, 10};
    assert(RefreshPalette(&State) && Queries == 1 && Allocations == 8);
    assert(State.Colors[0] == RGB(22, 33, 48));
    for (unsigned i = 0; i < 1000; ++i)
        for (unsigned Color = 0; Color < 8; ++Color) Fill(&State, nullptr, Rect, Color);
    assert(Fills == 8000 && Allocations == 8 && Queries == 1 && Deletions == 0);
    assert(!RefreshPalette(&State) && Queries == 2 && Allocations == 8);
    HighContrast = TRUE;
    assert(RefreshPalette(&State));
    assert(State.Colors[0] == GetSysColor(COLOR_WINDOW) && Allocations == 16 && Deletions == 8);
    assert(!RefreshPalette(&State) && Allocations == 16);
    HighContrast = FALSE;
    assert(RefreshPalette(&State) && State.Colors[0] == RGB(22, 33, 48));
    for (HBRUSH Brush : State.Brushes) DeleteObject(Brush);
    assert(Allocations == Deletions);
    puts("Sidebar palette repaint and refresh checks passed");
}
