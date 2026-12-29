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
SvgaFifoAdvance(ULONG Limit, ULONG Next, ULONG Stop, PULONG Following)
{
    if (Limit < SVGA_FIFO_START + 8 || (Limit & 3) ||
        Next < SVGA_FIFO_START || Next >= Limit || (Next & 3) ||
        Stop < SVGA_FIFO_START || Stop >= Limit || (Stop & 3))
        return FALSE;
    *Following = Next + 4 == Limit ? SVGA_FIFO_START : Next + 4;
    return TRUE;
}
