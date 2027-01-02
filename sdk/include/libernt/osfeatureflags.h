/*
 * PROJECT:     OS system feature flags
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Machine-wide feature switches shared by native and WoW64 applications
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <windef.h>
#include <winreg.h>

#define OS_FEATURE_FLAGS_KEY L"Software\\OS\\FeatureFlags"
#define OS_FEATURE_MAIN_THEME L"OSMainTheme"
#define OS_FEATURE_MAIN_THEME_LIGHT L"OSMainThemeLight"

static inline BOOL
OsSystemFeatureEnabled(PCWSTR Name)
{
    DWORD Value, Size = sizeof(Value);

    return RegGetValueW(HKEY_LOCAL_MACHINE, OS_FEATURE_FLAGS_KEY, Name,
                         RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &Value, &Size) == ERROR_SUCCESS &&
           Size == sizeof(Value) && Value != 0;
}
