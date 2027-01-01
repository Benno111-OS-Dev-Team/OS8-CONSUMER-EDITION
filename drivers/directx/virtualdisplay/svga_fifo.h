/*
 * PROJECT:     LiberNT VMware display miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SVGA II FIFO bounds and wraparound checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#define SVGA_FIFO_START 16
#define SVGA_CMD_UPDATE 1

static inline BOOLEAN
SvgaFifoAdvanceFrom(ULONG Start, ULONG Limit, ULONG Next, ULONG Stop, PULONG Following)
{
    if (Start < SVGA_FIFO_START || (Start & 3) || Limit <= Start ||
        Limit - Start < 8 || (Limit & 3) ||
        Next < Start || Next >= Limit || (Next & 3) ||
        Stop < Start || Stop >= Limit || (Stop & 3))
        return FALSE;
    *Following = Next + 4 == Limit ? Start : Next + 4;
    return TRUE;
}

static inline BOOLEAN
SvgaFifoAdvance(ULONG Limit, ULONG Next, ULONG Stop, PULONG Following)
{
    return SvgaFifoAdvanceFrom(SVGA_FIFO_START, Limit, Next, Stop, Following);
}
