/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local verbose startup replay, deferral and display handoff
 */

#include "ntos/kd64/kdverbose.c"
#include <hostrt.h>

ULONG KeBugCheckActive;
static INBV_DISPLAY_STATE State = INBV_DISPLAY_STATE_OWNED;
static BOOLEAN Installed = TRUE, Queued;
static PKDEFERRED_ROUTINE Routine;
static ULONG DrawCalls, DpcCalls;
static CHAR Log[4096], Drawn[8192];
static ULONG LogLength;
static ULONG64 Oldest;

BOOLEAN NTAPI InbvIsBootDriverInstalled(VOID) { return Installed; }
INBV_DISPLAY_STATE NTAPI InbvGetDisplayState(VOID) { return State; }
BOOLEAN NTAPI InbvResetDisplay(VOID) { return State == INBV_DISPLAY_STATE_OWNED; }
VOID NTAPI InbvUseCompactFont(VOID) { }
BOOLEAN NTAPI InbvQueryDisplayInfo(PVID_DISPLAY_INFO Info)
{
    Info->Width = 1025;
    Info->Height = 768;
    Info->CharacterWidth = 8;
    Info->CharacterHeight = 16;
    return TRUE;
}
VOID NTAPI InbvSolidColorFill(ULONG Left, ULONG Top, ULONG Right, ULONG Bottom, ULONG Color)
{
    HOST_CHECK(Left == 0 && Top == 0 && Right == 1024 && Bottom == 767);
    HOST_CHECK(Color == BV_COLOR_BLACK);
}
VOID NTAPI InbvSetScrollRegion(ULONG Left, ULONG Top, ULONG Right, ULONG Bottom)
{
    HOST_CHECK(Left == 0 && Top == 0 && Right == 1023 && Bottom == 767);
}
VOID NTAPI InbvSetTextColor(ULONG Color) { HOST_CHECK(Color == BV_COLOR_WHITE); }
VOID NTAPI InbvInstallDisplayStringFilter(INBV_DISPLAY_STRING_FILTER Filter) { HOST_CHECK(!Filter); }
BOOLEAN NTAPI InbvEnableDisplayString(BOOLEAN Enable) { HOST_CHECK(Enable); return TRUE; }
BOOLEAN NTAPI InbvDisplayString(PCSTR Text)
{
    HOST_CHECK(State == INBV_DISPLAY_STATE_OWNED && KeGetCurrentIrql() <= DISPATCH_LEVEL);
    HOST_CHECK(strlen(Drawn) + strlen(Text) < sizeof(Drawn));
    strcat(Drawn, Text);
    DrawCalls++;
    return TRUE;
}

ULONG NTAPI KdpCopyPrintBufferFrom(PULONG64 Position, PCHAR Buffer, ULONG Size, PULONG64 Lost)
{
    ULONG Count;
    *Lost = *Position < Oldest ? Oldest - *Position : 0;
    if (*Lost) *Position = Oldest;
    Count = (ULONG)min(LogLength - *Position, Size);
    memcpy(Buffer, Log + *Position, Count);
    *Position += Count;
    return Count;
}

VOID NTAPI KeInitializeDpc(PRKDPC Dpc, PKDEFERRED_ROUTINE DeferredRoutine, PVOID Context)
{
    Routine = DeferredRoutine;
    HOST_CHECK(Dpc == &KdpVerboseDpc && Context == NULL);
}
BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID First, PVOID Second)
{
    BOOLEAN Previous = Queued;
    HOST_CHECK(Dpc == &KdpVerboseDpc && First == NULL && Second == NULL);
    Queued = TRUE;
    DpcCalls++;
    return !Previous;
}

static VOID Append(PCSTR Text)
{
    ULONG Length = (ULONG)strlen(Text);
    HOST_CHECK(LogLength + Length < sizeof(Log));
    memcpy(Log + LogLength, Text, Length);
    LogLength += Length;
    KdVerboseBootNotify();
}

static VOID RunQueued(VOID)
{
    ULONG Iterations = 0;
    while (Queued && ++Iterations < 30)
    {
        Queued = FALSE;
        HostIrql = DISPATCH_LEVEL;
        Routine(&KdpVerboseDpc, NULL, NULL, NULL);
        HostIrql = PASSIVE_LEVEL;
    }
    HOST_CHECK(!Queued);
}

int main(void)
{
    ULONG Before;

    Append("normal boot log\n");
    HOST_CHECK(!KdStartVerboseBootDisplay() && !DrawCalls && !DpcCalls);

    KdConfigureVerboseBoot(TRUE);
    Oldest = LogLength;
    Append("early kernel log\n");
    HOST_CHECK(KdStartVerboseBootDisplay());
    HOST_CHECK(strstr(Drawn, "earlier") != NULL || strstr(Drawn, "Earlier") != NULL);
    HOST_CHECK(strstr(Drawn, "early kernel log") != NULL);
    HOST_CHECK(strstr(Drawn, "normal boot log") == NULL);
    Append("pre-DPC log\n");
    HOST_CHECK(strstr(Drawn, "pre-DPC log") != NULL);

    KdVerboseBootEnableDpc();
    RunQueued();
    Before = DrawCalls;
    HostIrql = HIGH_LEVEL;
    Append("deferred driver output\n");
    HOST_CHECK(DrawCalls == Before && Queued);
    HostIrql = PASSIVE_LEVEL;
    RunQueued();
    HOST_CHECK(strstr(Drawn, "deferred driver output") != NULL);

    /* A large burst takes additional bounded batches rather than being dropped. */
    memset(Log + LogLength, 'X', 1200);
    LogLength += 1200;
    Append("end of burst\n");
    RunQueued();
    HOST_CHECK(strstr(Drawn, "end of burst") != NULL);
    HOST_CHECK(KdpVerbosePosition == LogLength);

    Append("pending handoff\n");
    Before = DrawCalls;
    State = INBV_DISPLAY_STATE_LOST;
    KdStopVerboseBootDisplay();
    RunQueued();
    HOST_CHECK(DrawCalls == Before && !KdVerboseBootEnabled());
    State = INBV_DISPLAY_STATE_OWNED;
    Append("desktop log\n");
    HOST_CHECK(DrawCalls == Before && !Queued);

    return 0;
}
