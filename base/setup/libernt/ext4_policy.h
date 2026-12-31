/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Eligibility rules for a new EXT4 data partition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

static inline BOOLEAN
Ext4FormatPlanAllowed(BOOLEAN NewVolume, BOOLEAN SystemVolume, BOOLEAN InstallVolume, BOOLEAN Upgrade)
{
    return NewVolume && !SystemVolume && !InstallVolume && !Upgrade;
}
