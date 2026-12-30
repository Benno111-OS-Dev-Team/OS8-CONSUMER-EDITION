/*
 * PROJECT:     LiberNT Cache Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dirty-page budget and run selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline ULONG64
CcDirtyLimitBits(ULONG64 Bits, ULONG MaximumPages, ULONG *Count)
{
    if (*Count > MaximumPages)
    {
        ULONG Drop = *Count - MaximumPages;
        if (MaximumPages == 0)
            Bits = 0;
        else
            while (Drop--)
                Bits &= Bits - 1;
        *Count = MaximumPages;
    }
    return Bits;
}

static inline void
CcDirtyNextRun(ULONG64 Bits, ULONG *First, ULONG *End)
{
    ULONG64 Inverse;
    *First = CC_POPCOUNT64((Bits & (0ULL - Bits)) - 1);
    Inverse = ~(Bits >> *First);
    *End = Inverse ? *First + CC_POPCOUNT64((Inverse & (0ULL - Inverse)) - 1) : 64;
}
