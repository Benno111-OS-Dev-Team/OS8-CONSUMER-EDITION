/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Effective theme selection for the OS-MAIN machine profile
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <winbase.h>
#include <winuser.h>
#include <libernt/lnttheme.h>
#include <libernt/osfeatureflags.h>

#define OS_MAIN_DARK_PACKAGE L"org.os.main.dark"
#define OS_MAIN_LIGHT_PACKAGE L"org.os.main.light"

static inline BOOL
OsMainThemePackage(PCWSTR Name)
{
    return !lstrcmpiW(Name, OS_MAIN_DARK_PACKAGE) || !lstrcmpiW(Name, OS_MAIN_LIGHT_PACKAGE);
}

/* The accessibility high-contrast theme takes precedence over this appearance profile. */
static inline BOOL
OsMainThemeActive(void)
{
    HIGHCONTRASTW Contrast = { sizeof(Contrast) };
    BOOL HighContrast;

    if (!OsSystemFeatureEnabled(OS_FEATURE_MAIN_THEME))
        return FALSE;
    HighContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(Contrast), &Contrast, 0) &&
                   (Contrast.dwFlags & HCF_HIGHCONTRASTON);
    if (Contrast.lpszDefaultScheme)
        LocalFree(Contrast.lpszDefaultScheme);
    return !HighContrast;
}

static inline PCWSTR
OsMainThemeSelection(PCWSTR Value)
{
    BOOL Light;

    if (!OsMainThemeActive())
        return NULL;
    Light = OsSystemFeatureEnabled(OS_FEATURE_MAIN_THEME_LIGHT);
    if (!lstrcmpW(Value, LNT_THEME_VALUE_GLOBAL) || !lstrcmpW(Value, LNT_THEME_VALUE_LAYOUT))
        return Light ? OS_MAIN_LIGHT_PACKAGE : OS_MAIN_DARK_PACKAGE;
    if (!lstrcmpW(Value, LNT_THEME_VALUE_COLORS))
        return Light ? L"OSMainLight" : L"OSMainDark";
    if (!lstrcmpW(Value, LNT_THEME_VALUE_STYLE) || !lstrcmpW(Value, LNT_THEME_VALUE_DECORATION))
        return Light ? L"os-main-light" : L"os-main-dark";
    if (!lstrcmpW(Value, LNT_THEME_VALUE_WIDGETSTYLE))
        return L"Breeze";
    if (!lstrcmpW(Value, LNT_THEME_VALUE_WIDGETS))
        return L"";
    if (!lstrcmpW(Value, LNT_THEME_VALUE_FONT))
        return L"Segoe UI Variable Text,10";
    return NULL;
}
