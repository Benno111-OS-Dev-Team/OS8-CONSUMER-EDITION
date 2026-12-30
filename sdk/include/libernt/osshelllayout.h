/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OS desktop sidebar geometry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _OSSHELL_RECT
{
    int left, top, right, bottom;
} OSSHELL_RECT;

static inline int
OsShellScale(int Value, unsigned int Dpi)
{
    return (Value * (int)(Dpi ? Dpi : 96) + 48) / 96;
}

static inline int
OsShellSidebarLayout(const OSSHELL_RECT *Primary, unsigned int Dpi, int Enabled, int Left,
                     OSSHELL_RECT *Work, OSSHELL_RECT *Sidebar)
{
    int Width = Primary->right - Primary->left;
    int Height = Primary->bottom - Primary->top;
    int SideWidth = OsShellScale(208, Dpi);

    *Work = *Primary;
    Sidebar->left = Sidebar->right = Sidebar->top = Sidebar->bottom = 0;
    if (!Enabled || Width < OsShellScale(640, Dpi) || Height < OsShellScale(260, Dpi))
        return 0;

    *Sidebar = *Primary;
    if (Left)
        Work->left = Sidebar->right = Primary->left + SideWidth;
    else
        Work->right = Sidebar->left = Primary->right - SideWidth;
    return 1;
}

static inline int
OsShellSidebarScroll(int Offset, int Content, int Viewport)
{
    int Limit = Content > Viewport ? Content - Viewport : 0;
    return Offset < 0 ? 0 : Offset > Limit ? Limit : Offset;
}

typedef struct _OSSHELL_LAYOUT_STAMP
{
    int Width, Height, Scroll;
    unsigned int Dpi;
} OSSHELL_LAYOUT_STAMP;

static inline int
OsShellSidebarLayoutChanged(OSSHELL_LAYOUT_STAMP *Stamp, int Width, int Height, int Scroll, unsigned int Dpi)
{
    if (Stamp->Width == Width && Stamp->Height == Height && Stamp->Scroll == Scroll && Stamp->Dpi == Dpi)
        return 0;
    Stamp->Width = Width;
    Stamp->Height = Height;
    Stamp->Scroll = Scroll;
    Stamp->Dpi = Dpi;
    return 1;
}
