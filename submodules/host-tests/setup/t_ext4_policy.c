/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reject EXT4 formatting during upgrades and on boot volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
typedef int BOOLEAN;
#include "../../../base/setup/libernt/ext4_policy.h"

int main(void)
{
    unsigned Mask;
    for (Mask = 0; Mask < 16; Mask++)
        assert(!!Ext4FormatPlanAllowed(Mask & 1, Mask & 2, Mask & 4, Mask & 8) == (Mask == 1));
    puts("EXT4 installer policy: 16 combinations passed");
    return 0;
}
