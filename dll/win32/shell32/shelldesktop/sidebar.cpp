/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OS desktop sidebar places, applications and tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelldesktop.h"
#include <libernt/osshelllayout.h>

#define SIDEBAR_CLASS L"OSDesktopSidebar"
#define SIDEBAR_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"
#define SIDEBAR_FIRST_BUTTON 100

struct SIDEBAR_ITEM
{
    PCWSTR Label;
    INT Folder;
    PCWSTR File;
    PCWSTR Args;
};

static const SIDEBAR_ITEM Items[] =
{
    { L"Home", CSIDL_PROFILE, NULL, NULL },
    { L"Documents", CSIDL_PERSONAL, NULL, NULL },
    { L"Desktop", CSIDL_DESKTOPDIRECTORY, NULL, NULL },
    { L"Apps", CSIDL_COMMON_PROGRAMS, NULL, NULL },
    { L"Terminal", CSIDL_SYSTEM, L"terminal.exe", NULL },
    { L"Files", CSIDL_WINDOWS, L"explorer.exe", NULL },
    { L"Notes", CSIDL_SYSTEM, L"notepad.exe", NULL },
    { L"Calc", CSIDL_SYSTEM, L"calc.exe", NULL },
    { L"Settings", CSIDL_WINDOWS, L"ImmersiveControlPanel\\SystemSettings.exe", NULL },
    { L"Clock", CSIDL_SYSTEM, L"control.exe", L"timedate.cpl" },
    { L"Browser", CSIDL_PROGRAM_FILES, L"Internet Explorer\\iexplore.exe", NULL },
    { L"Store", CSIDL_SYSTEM, L"lntget.exe", L"gui" },
    { L"Help", CSIDL_WINDOWS, L"readme.txt", NULL },
    { L"Apps", CSIDL_COMMON_PROGRAMS, NULL, NULL },
};

static const struct
{
    PCWSTR Label;
    UINT First, Count, Columns;
} Groups[] =
{
    { L"Places", 0, 4, 1 },
    { L"Launcher", 4, 6, 2 },
    { L"Tools", 10, 4, 2 },
};

struct SIDEBAR_STATE
{
    HWND Buttons[_countof(Items)];
    HICON Icons[_countof(Items)];
    HFONT Font;
    UINT Dpi;
    INT Scroll, Content, Wheel;
    OSSHELL_LAYOUT_STAMP Layout;
    COLORREF Colors[8];
    HBRUSH Brushes[8];
};

static INT
Scale(const SIDEBAR_STATE *State, INT Value)
{
    return OsShellScale(Value, State->Dpi);
}

static BOOL
GetPath(const SIDEBAR_ITEM &Item, PWSTR Path)
{
    if (FAILED(SHGetFolderPathW(NULL, Item.Folder, NULL, SHGFP_TYPE_CURRENT, Path)))
        return FALSE;
    if (Item.File && (lstrcmpiW(Item.Label, L"Settings") == 0 || lstrcmpiW(Item.Label, L"Clock") == 0) &&
        SHRestricted(REST_NOCONTROLPANEL))
        return FALSE;
    if (Item.File && !PathAppendW(Path, Item.File))
        return FALSE;
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
RefreshPalette(SIDEBAR_STATE *State)
{
    static const COLORREF Colors[] = {
        RGB(22, 33, 48), RGB(29, 43, 60), RGB(34, 50, 70), RGB(47, 71, 98),
        RGB(234, 244, 255), RGB(168, 189, 212), RGB(77, 124, 178), RGB(49, 70, 95)
    };
    static const INT SystemColors[] = {
        COLOR_WINDOW, COLOR_WINDOW, COLOR_BTNFACE, COLOR_HIGHLIGHT,
        COLOR_WINDOWTEXT, COLOR_WINDOWTEXT, COLOR_HIGHLIGHT, COLOR_WINDOWTEXT
    };
    HIGHCONTRASTW Contrast = { sizeof(Contrast) };
    BOOL HighContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(Contrast), &Contrast, 0) &&
                        (Contrast.dwFlags & HCF_HIGHCONTRASTON);
    BOOL Changed = FALSE;
    for (UINT Index = 0; Index < _countof(Colors); ++Index)
    {
        COLORREF Color = HighContrast ? GetSysColor(SystemColors[Index]) : Colors[Index];
        if (State->Brushes[Index] && State->Colors[Index] == Color)
            continue;
        if (State->Brushes[Index])
            DeleteObject(State->Brushes[Index]);
        State->Colors[Index] = Color;
        State->Brushes[Index] = CreateSolidBrush(Color);
        Changed = TRUE;
    }
    return Changed;
}

static VOID
Fill(const SIDEBAR_STATE *State, HDC Dc, const RECT &Rect, UINT Index)
{
    if (State->Brushes[Index])
    {
        FillRect(Dc, &Rect, State->Brushes[Index]);
    }
    else
    {
        HBRUSH Brush = CreateSolidBrush(State->Colors[Index]);
        if (Brush)
        {
            FillRect(Dc, &Rect, Brush);
            DeleteObject(Brush);
        }
    }
}

static VOID
Text(HDC Dc, PCWSTR Label, RECT Rect, COLORREF Color, UINT Flags)
{
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, Color);
    DrawTextW(Dc, Label, -1, &Rect, Flags | DT_NOPREFIX);
}

static INT
GroupHeight(const SIDEBAR_STATE *State, UINT Index)
{
    UINT Rows = (Groups[Index].Count + Groups[Index].Columns - 1) / Groups[Index].Columns;
    return Scale(State, 32 + 40 * Rows);
}

static VOID
UpdateControls(HWND Window, SIDEBAR_STATE *State)
{
    RECT Client;
    SCROLLINFO Info = { sizeof(Info), SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL };
    GetClientRect(Window, &Client);
    if (Client.right <= 0 || Client.bottom <= 0)
        return;

    State->Content = Scale(State, 54);
    for (UINT Group = 0; Group < _countof(Groups); ++Group)
        State->Content += GroupHeight(State, Group) + Scale(State, 9);
    State->Scroll = OsShellSidebarScroll(State->Scroll, State->Content, Client.bottom);
    if (!OsShellSidebarLayoutChanged(&State->Layout, Client.right, Client.bottom, State->Scroll, State->Dpi))
        return;
    Info.nMax = State->Content - 1;
    Info.nPage = Client.bottom;
    Info.nPos = State->Scroll;
    SetScrollInfo(Window, SB_VERT, &Info, TRUE);

    INT Y = Scale(State, 48) - State->Scroll;
    const INT Left = Scale(State, 8), Inset = Scale(State, 5), Gap = Scale(State, 4);
    for (UINT Group = 0; Group < _countof(Groups); ++Group)
    {
        const INT Columns = Groups[Group].Columns;
        const INT Row = Scale(State, 40);
        const INT Width = max(1, (Client.right - 2 * (Left + Inset) - (Columns - 1) * Gap) / Columns);
        for (UINT Item = 0; Item < Groups[Group].Count; ++Item)
        {
            INT X = Left + Inset + (INT)(Item % Columns) * (Width + Gap);
            INT Top = Y + Scale(State, 28) + (INT)(Item / Columns) * Row;
            SetWindowPos(State->Buttons[Groups[Group].First + Item], NULL, X, Top, Width, Row - Gap,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        Y += GroupHeight(State, Group) + Scale(State, 9);
    }
    InvalidateRect(Window, NULL, TRUE);
}

static VOID
SetDpi(HWND Window, SIDEBAR_STATE *State, UINT Dpi)
{
    if (State->Dpi == Dpi && State->Font)
        return;
    HFONT Old = State->Font;
    State->Dpi = Dpi ? Dpi : 96;
    State->Font = CreateFontW(-Scale(State, 13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    for (UINT Index = 0; Index < _countof(Items); ++Index)
        SendMessageW(State->Buttons[Index], WM_SETFONT, (WPARAM)State->Font, FALSE);
    if (Old)
        DeleteObject(Old);
    UpdateControls(Window, State);
}

static VOID
DrawSidebar(HWND Window, const SIDEBAR_STATE *State)
{
    PAINTSTRUCT Paint;
    HDC Dc = BeginPaint(Window, &Paint);
    RECT Rect;
    GetClientRect(Window, &Rect);
    Fill(State, Dc, Rect, 0);
    RECT Edge = {0, 0, Scale(State, 1), Rect.bottom};
    Fill(State, Dc, Edge, 7);
    HFONT Old = State->Font ? (HFONT)SelectObject(Dc, State->Font) : NULL;
    INT Left = Scale(State, 8), Right = Rect.right - Left, Y = -State->Scroll;
    RECT Header = {Left, Y, Right, Y + Scale(State, 48)};
    Text(Dc, L"Sidebar Widgets", Header, State->Colors[4], DT_SINGLELINE | DT_VCENTER);
    Y += Scale(State, 48);
    for (UINT Group = 0; Group < _countof(Groups); ++Group)
    {
        RECT Card = {Left, Y, Right, Y + GroupHeight(State, Group)};
        Fill(State, Dc, Card, 1);
        RECT Caption = {Left + Scale(State, 7), Y, Right - Scale(State, 4), Y + Scale(State, 26)};
        Text(Dc, Groups[Group].Label, Caption, State->Colors[5], DT_SINGLELINE | DT_VCENTER);
        Y += GroupHeight(State, Group) + Scale(State, 9);
    }
    if (Old)
        SelectObject(Dc, Old);
    EndPaint(Window, &Paint);
}

static VOID
DrawItem(const SIDEBAR_STATE *State, const DRAWITEMSTRUCT *Draw)
{
    UINT Index = Draw->CtlID - SIDEBAR_FIRST_BUTTON;
    if (Index >= _countof(Items))
        return;
    RECT Rect = Draw->rcItem;
    BOOL Active = Draw->itemState & (ODS_SELECTED | ODS_HOTLIGHT);
    COLORREF Ink = State->Colors[(Draw->itemState & ODS_DISABLED) ? 5 : 4];
    Fill(State, Draw->hDC, Rect, Active ? 3 : 2);
    RECT Accent = Rect;
    Accent.right = Accent.left + Scale(State, 2);
    Fill(State, Draw->hDC, Accent, 6);
    INT IconSize = Scale(State, 16);
    INT X = Rect.left + Scale(State, 5);
    INT Y = Rect.top + (Rect.bottom - Rect.top - IconSize) / 2;
    if (State->Icons[Index])
    {
        DrawIconEx(Draw->hDC, X, Y, State->Icons[Index], IconSize, IconSize, 0, NULL, DI_NORMAL);
        X += IconSize + Scale(State, 4);
    }
    RECT Label = Rect;
    Label.left = X;
    Label.right -= Scale(State, 2);
    HFONT Old = State->Font ? (HFONT)SelectObject(Draw->hDC, State->Font) : NULL;
    Text(Draw->hDC, Items[Index].Label, Label, Ink, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (Old)
        SelectObject(Draw->hDC, Old);
    if (Draw->itemState & ODS_FOCUS)
    {
        InflateRect(&Rect, -1, -1);
        DrawFocusRect(Draw->hDC, &Rect);
    }
}

static VOID
Activate(HWND Window, UINT Index)
{
    WCHAR Path[MAX_PATH];
    if (Index < _countof(Items) && GetPath(Items[Index], Path))
        ShellExecuteW(Window, L"open", Path, Items[Index].Args, NULL, SW_SHOWNORMAL);
}

static LRESULT CALLBACK
SidebarProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    SIDEBAR_STATE *State = (SIDEBAR_STATE *)GetWindowLongPtrW(Window, GWLP_USERDATA);
    switch (Message)
    {
        case WM_NCCREATE:
            State = (SIDEBAR_STATE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*State));
            if (!State)
                return FALSE;
            SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)State);
            return TRUE;
        case WM_CREATE:
            RefreshPalette(State);
            for (UINT Index = 0; Index < _countof(Items); ++Index)
            {
                WCHAR Path[MAX_PATH];
                SHFILEINFOW Info = {};
                BOOL Available = GetPath(Items[Index], Path);
                State->Buttons[Index] = CreateWindowExW(0, L"BUTTON", Items[Index].Label,
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_NOTIFY,
                    0, 0, 1, 1, Window, (HMENU)(ULONG_PTR)(SIDEBAR_FIRST_BUTTON + Index), shell32_hInstance, NULL);
                if (!State->Buttons[Index])
                    return -1;
                if (Available && SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_ICON | SHGFI_SMALLICON))
                    State->Icons[Index] = Info.hIcon;
                EnableWindow(State->Buttons[Index], Available);
            }
            SetDpi(Window, State, GetDpiForWindow(Window));
            return 0;
        case WM_SIZE:
            if (State && State->Dpi)
                UpdateControls(Window, State);
            return 0;
        case WM_SYSCOLORCHANGE:
        case WM_SETTINGCHANGE:
            if (State && RefreshPalette(State))
                RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            DrawSidebar(Window, State);
            return 0;
        case WM_DRAWITEM:
            DrawItem(State, (const DRAWITEMSTRUCT *)lParam);
            return TRUE;
        case WM_COMMAND:
            if (HIWORD(wParam) == BN_CLICKED)
                Activate(Window, LOWORD(wParam) - SIDEBAR_FIRST_BUTTON);
            else if (HIWORD(wParam) == BN_SETFOCUS && lParam)
            {
                RECT Button, Client;
                if (GetWindowRect((HWND)lParam, &Button) && GetClientRect(Window, &Client))
                {
                    MapWindowPoints(NULL, Window, (POINT *)&Button, 2);
                    if (Button.top < 0)
                        State->Scroll += Button.top;
                    else if (Button.bottom > Client.bottom)
                        State->Scroll += Button.bottom - Client.bottom;
                    UpdateControls(Window, State);
                }
            }
            return 0;
        case WM_MOUSEWHEEL:
            State->Wheel += GET_WHEEL_DELTA_WPARAM(wParam);
            State->Scroll -= (State->Wheel / WHEEL_DELTA) * Scale(State, 40);
            State->Wheel %= WHEEL_DELTA;
            UpdateControls(Window, State);
            return 0;
        case WM_VSCROLL:
        {
            SCROLLINFO Info = { sizeof(Info), SIF_TRACKPOS | SIF_PAGE };
            GetScrollInfo(Window, SB_VERT, &Info);
            switch (LOWORD(wParam))
            {
                case SB_LINEUP: State->Scroll -= Scale(State, 40); break;
                case SB_LINEDOWN: State->Scroll += Scale(State, 40); break;
                case SB_PAGEUP: State->Scroll -= (INT)Info.nPage; break;
                case SB_PAGEDOWN: State->Scroll += (INT)Info.nPage; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: State->Scroll = Info.nTrackPos; break;
                case SB_TOP: State->Scroll = 0; break;
                case SB_BOTTOM: State->Scroll = State->Content; break;
            }
            UpdateControls(Window, State);
            return 0;
        }
        case WM_NCDESTROY:
            if (State)
            {
                for (UINT Index = 0; Index < _countof(Items); ++Index)
                {
                    if (State->Icons[Index])
                        DestroyIcon(State->Icons[Index]);
                }
                for (UINT Index = 0; Index < _countof(State->Brushes); ++Index)
                    if (State->Brushes[Index])
                        DeleteObject(State->Brushes[Index]);
                if (State->Font)
                    DeleteObject(State->Font);
                HeapFree(GetProcessHeap(), 0, State);
                SetWindowLongPtrW(Window, GWLP_USERDATA, 0);
            }
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
ReadSidebarPreference(PCWSTR Name, BOOL Fallback)
{
    DWORD Value, Size = sizeof(Value);
    if (RegGetValueW(HKEY_CURRENT_USER, SIDEBAR_KEY, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
        return Fallback;
    return Value != 0;
}

HWND
DesktopSidebarCreate(HWND Parent)
{
    WNDCLASSW Class = {};
    Class.lpfnWndProc = SidebarProc;
    Class.hInstance = shell32_hInstance;
    Class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    Class.lpszClassName = SIDEBAR_CLASS;
    if (!RegisterClassW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;
    return CreateWindowExW(0, SIDEBAR_CLASS, L"Desktop sidebar", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_VSCROLL,
                          0, 0, 1, 1, Parent, NULL, shell32_hInstance, NULL);
}

BOOL
DesktopSidebarReserve(HWND Sidebar, RECT *Area, RECT *Bounds, UINT Dpi)
{
    OSSHELL_RECT Primary = {Area->left, Area->top, Area->right, Area->bottom}, Work, Side;
    if (!Sidebar || !OsShellSidebarLayout(&Primary, Dpi, ReadSidebarPreference(L"OSDesktopSidebar", TRUE),
                                          ReadSidebarPreference(L"OSDesktopSidebarLeft", FALSE), &Work, &Side))
        return FALSE;
    SetRect(Area, Work.left, Work.top, Work.right, Work.bottom);
    SetRect(Bounds, Side.left, Side.top, Side.right, Side.bottom);
    return TRUE;
}

VOID
DesktopSidebarPosition(HWND Sidebar, const RECT *Bounds, UINT Dpi)
{
    if (!Sidebar)
        return;
    if (!Bounds)
    {
        ShowWindow(Sidebar, SW_HIDE);
        return;
    }
    SIDEBAR_STATE *State = (SIDEBAR_STATE *)GetWindowLongPtrW(Sidebar, GWLP_USERDATA);
    if (!State)
        return;
    RECT Actual;
    BOOL DpiChanged = State->Dpi != Dpi || !State->Font;
    SetDpi(Sidebar, State, Dpi);
    if (!DpiChanged && IsWindowVisible(Sidebar) && GetWindowRect(Sidebar, &Actual))
    {
        MapWindowPoints(NULL, GetParent(Sidebar), (POINT *)&Actual, 2);
        if (EqualRect(&Actual, Bounds) && GetWindow(Sidebar, GW_HWNDPREV) == NULL)
            return;
    }
    SetWindowPos(Sidebar, HWND_TOP, Bounds->left, Bounds->top, Bounds->right - Bounds->left,
                 Bounds->bottom - Bounds->top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RedrawWindow(Sidebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}
