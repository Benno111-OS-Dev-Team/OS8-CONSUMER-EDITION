/*
 * PROJECT:     LiberNT virtual display miniports
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared virtual display scanout provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include "softgpu.h"

#define VDISP_TAG 'dVsO'

typedef struct _VDISP_CONTEXT
{
    KEVENT Wake, Done;
    volatile LONG Stop;
    BOOLEAN Running;
    ULONG Width, Height, Pitch;
} VDISP_CONTEXT;

NTSTATUS VdispOpen(PDXGK_INTERFACE Interface, PSOFTGPU_PLATFORM_CONFIG Config,
                   VDISP_CONTEXT **Context);
NTSTATUS VdispRefresh(VDISP_CONTEXT *Context);
NTSTATUS VdispClose(VDISP_CONTEXT *Context);
BOOLEAN VdispReadPci(PDXGK_INTERFACE Interface, PUCHAR Config);
BOOLEAN VdispBar(PDXGK_INTERFACE Interface, const UCHAR *Config, ULONG Bar,
                 BOOLEAN Port, PHYSICAL_ADDRESS *Address, PULONG Length);
VOID VdispDelay(VOID);
