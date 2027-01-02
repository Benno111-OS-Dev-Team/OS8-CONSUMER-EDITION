/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-user OS-MAIN desktop feature switches
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <windef.h>
#include <winreg.h>

#define OSSHELL_FEATURE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"
#define OSSHELL_FEATURE_PANEL L"OSMainDesktopPanel"
#define OSSHELL_FEATURE_START_MENU L"OSMainStartMenu"
#define OSSHELL_FEATURE_SIDEBAR L"OSDesktopSidebar"
#define OSSHELL_FEATURE_TASKBAR_PINS L"OSMainTaskbarPins"
#define OSSHELL_FEATURE_START_PINS L"OSMainStartPins"
#define OSSHELL_FEATURE_CHANGE L"OSMainDesktopFeatures"

static inline BOOL
OsShellFeatureEnabled(PCWSTR Name)
{
    DWORD Value, Size = sizeof(Value);

    if (RegGetValueW(HKEY_CURRENT_USER, OSSHELL_FEATURE_KEY, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) !=
            ERROR_SUCCESS || Size != sizeof(Value))
        return TRUE;
    return Value != 0;
}
