/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Local startup log, independent of debugger transports
 */

#include <ntoskrnl.h>
#include <drivers/bootvid/display.h>

#define VERBOSE_CHUNK 256
#define VERBOSE_BATCH 2

static LONG KdpVerboseRequested;
static LONG KdpVerboseReady;
static LONG KdpVerboseDpcReady;
static LONG KdpVerboseDrawing;
static LONG KdpVerbosePending;
static KDPC KdpVerboseDpc;
static ULONG64 KdpVerbosePosition;

VOID NTAPI
KdConfigureVerboseBoot(BOOLEAN Enabled)
{
    InterlockedExchange(&KdpVerboseRequested, Enabled);
}

VOID NTAPI
KdStopVerboseBootDisplay(VOID)
{
    /* A queued DPC will observe this before trying to draw. */
    InterlockedExchange(&KdpVerboseRequested, FALSE);
}

BOOLEAN NTAPI
KdVerboseBootEnabled(VOID)
{
    if (!ReadAcquire(&KdpVerboseRequested) || KeBugCheckActive)
        return FALSE;

    if (ReadAcquire(&KdpVerboseReady) &&
        InbvGetDisplayState() != INBV_DISPLAY_STATE_OWNED)
    {
        KdStopVerboseBootDisplay();
        return FALSE;
    }

    return TRUE;
}

static VOID
KdpVerboseDrain(VOID)
{
    CHAR Text[VERBOSE_CHUNK + 1];
    ULONG Count, Index, Batch;
    ULONG64 Lost;

    if (!KdVerboseBootEnabled() || !ReadAcquire(&KdpVerboseReady) ||
        InterlockedCompareExchange(&KdpVerboseDrawing, TRUE, FALSE))
        return;

    InterlockedExchange(&KdpVerbosePending, FALSE);
    for (Batch = 0; Batch < VERBOSE_BATCH && KdVerboseBootEnabled(); ++Batch)
    {
        Count = KdpCopyPrintBufferFrom(&KdpVerbosePosition, Text, VERBOSE_CHUNK, &Lost);
        if (Lost && KdVerboseBootEnabled())
            InbvDisplayString("\n[Earlier boot log output was overwritten]\n");
        if (!Count)
            break;

        for (Index = 0; Index < Count; ++Index)
        {
            if (Text[Index] == ANSI_NULL)
                Text[Index] = ' ';
        }
        Text[Count] = ANSI_NULL;

        if (!KdVerboseBootEnabled() || !InbvDisplayString(Text))
            break;
    }

    if (Batch == VERBOSE_BATCH)
        InterlockedExchange(&KdpVerbosePending, TRUE);

    InterlockedExchange(&KdpVerboseDrawing, FALSE);

    if (KdVerboseBootEnabled() && ReadAcquire(&KdpVerbosePending) &&
        ReadAcquire(&KdpVerboseDpcReady))
        KeInsertQueueDpc(&KdpVerboseDpc, NULL, NULL);
}

static VOID NTAPI
KdpVerboseDpcRoutine(PKDPC Dpc, PVOID Context, PVOID Arg1, PVOID Arg2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    KdpVerboseDrain();
}

BOOLEAN NTAPI
KdStartVerboseBootDisplay(VOID)
{
    VID_DISPLAY_INFO Info;

    if (!KdVerboseBootEnabled())
        return FALSE;
    if (!InbvIsBootDriverInstalled() || !InbvResetDisplay())
    {
        KdStopVerboseBootDisplay();
        return FALSE;
    }

    InbvUseCompactFont();
    if (!InbvQueryDisplayInfo(&Info) || !Info.CharacterWidth ||
        !Info.CharacterHeight || Info.Width < Info.CharacterWidth ||
        Info.Height < Info.CharacterHeight)
    {
        KdStopVerboseBootDisplay();
        return FALSE;
    }

    InbvSolidColorFill(0, 0, Info.Width - 1, Info.Height - 1, BV_COLOR_BLACK);
    InbvSetScrollRegion(0, 0, Info.Width - Info.Width % Info.CharacterWidth - 1,
                        Info.Height - 1);
    InbvSetTextColor(BV_COLOR_WHITE);
    InbvInstallDisplayStringFilter(NULL);
    InbvEnableDisplayString(TRUE);
    InbvDisplayString("OS - Verbose startup (local log)\n\n");
    InterlockedExchange(&KdpVerboseReady, TRUE);

    /* Replay early kernel messages from the existing ring. */
    KdpVerboseDrain();
    return TRUE;
}

VOID NTAPI
KdVerboseBootEnableDpc(VOID)
{
    if (!KdVerboseBootEnabled() || !ReadAcquire(&KdpVerboseReady))
        return;

    KeInitializeDpc(&KdpVerboseDpc, KdpVerboseDpcRoutine, NULL);
    InterlockedExchange(&KdpVerboseDpcReady, TRUE);
    KeInsertQueueDpc(&KdpVerboseDpc, NULL, NULL);
}

VOID NTAPI
KdVerboseBootNotify(VOID)
{
    if (!KdVerboseBootEnabled() || !ReadAcquire(&KdpVerboseReady))
        return;

    /* Printing may happen with interrupts disabled. Never draw at that IRQL. */
    if (ReadAcquire(&KdpVerboseDpcReady))
    {
        if (!InterlockedExchange(&KdpVerbosePending, TRUE) &&
            !ReadAcquire(&KdpVerboseDrawing))
            KeInsertQueueDpc(&KdpVerboseDpc, NULL, NULL);
    }
    else if (KeGetCurrentIrql() <= APC_LEVEL)
    {
        InterlockedExchange(&KdpVerbosePending, TRUE);
        KdpVerboseDrain();
    }
}
