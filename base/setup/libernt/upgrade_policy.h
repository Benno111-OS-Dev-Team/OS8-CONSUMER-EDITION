/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OS 8 media upgrade product and build compatibility
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <wchar.h>

typedef enum _UPGRADE_PRODUCT
{
    UpgradeProductUnknown,
    UpgradeProductLiberNT,
    UpgradeProductOS8
} UPGRADE_PRODUCT;

static inline UPGRADE_PRODUCT
UpgradeProductFromName(const wchar_t* Product)
{
    if (!Product)
        return UpgradeProductUnknown;
    if (wcscmp(Product, L"LiberNT Operating System") == 0 ||
        wcscmp(Product, L"LiberNT") == 0)
        return UpgradeProductLiberNT;
    if (wcscmp(Product, L"OS Operating System") == 0 || wcscmp(Product, L"OS") == 0 ||
        wcscmp(Product, L"OS 8 Operating System") == 0 ||
        wcscmp(Product, L"OS 8") == 0)
        return UpgradeProductOS8;
    return UpgradeProductUnknown;
}

static inline BOOL
CanUpgradeBuild(UPGRADE_PRODUCT Product, ULONG InstalledBuild, ULONG MediaBuild)
{
    if (Product == UpgradeProductLiberNT)
        return TRUE;
    return Product == UpgradeProductOS8 &&
           (!InstalledBuild || (MediaBuild && MediaBuild > InstalledBuild));
}
