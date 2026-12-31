/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A debugging choice of the boot menu replaces the network debugger mode the boot entry carries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../bootloader/winload/startup.c"
#include <libernt/drivers/bootvid/startup_layout.h>

#undef printf
int printf(const char *, ...);

#define BM_PROFILE_DEBUGGING          1
#define BM_PROFILE_REMOTE_DEBUGGING   2
#define BM_PROFILE_ISOLATED_DEBUGGING 3

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

static CHAR Options[512];

static ULONG Count(PCSTR Name)
{
    SIZE_T Length = strlen(Name);
    PCSTR Cursor = Options;
    ULONG Found = 0;

    while ((Cursor = strstr(Cursor, Name)) != NULL)
    {
        if ((Cursor == Options || Cursor[-1] == ' ') &&
            (Name[Length - 1] == '=' || !Cursor[Length] || Cursor[Length] == ' '))
        {
            Found++;
        }
        Cursor += Length;
    }
    return Found;
}

static void Choose(ULONG Profile, PCSTR Stored)
{
    BM_STARTUP Startup;

    RtlZeroMemory(&Startup, sizeof(Startup));
    Startup.Profile = Profile;
    strcpy(Options, Stored);
    CHECK(AppendBootTimeOptions(Options, sizeof(Options), &Startup));
}

int main(void)
{
    static const PCSTR Stored[] =
    {
        "",
        "KDWATCHDOG=0 DEBUGPORT=FILE",
        "KDWATCHDOG=0 DEBUGPORT=FILE DEBUGPORT=NET LOCAL_BROADCAST=1",
        "DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 CRASH_RELAY=1 KDWATCHDOG=0",
        "local_broadcast=1 crash_relay=1 KDWATCHDOG=0",
    };
    ULONG i;

    CHECK(OsVerboseBootRequestedWide(L"MININT /verboseboot", 19));
    CHECK(!OsVerboseBootRequestedWide(L"MININT VERBOSEBOOTX", 19));
    CHECK(!OsVerboseBootRequestedWide(L"VERBOSEBOOT", 10));
    CHECK(OsVerboseBootRequestedWide(L"VERBOSEBOOT", 11));
    CHECK(!OsVerboseBootRequestedWide(NULL, 11));
    CHECK(OsSetupMessagesRequested("MININT /setupmessages"));
    CHECK(!OsSetupMessagesRequested("SETUPMESSAGESX"));
    CHECK(OsSetupMessagesRequestedWide(L"SETUPMESSAGES", 13));
    CHECK(!OsSetupMessagesRequestedWide(L"SETUPMESSAGES", 12));
    CHECK(!OsVerboseBootRequested("SETUPMESSAGES"));
    {
        const ULONG Sizes[][2] = {{320,240},{640,480},{1024,768},{1920,1080},{3840,2160}};
        INBV_STARTUP_RECT Logo, Bar;
        for (i = 0; i < RTL_NUMBER_OF(Sizes); ++i)
        {
            ULONG Width = Sizes[i][0], Height = Sizes[i][1];
            CHECK(InbvStartupLayout(Width, Height, 216, 180, &Logo, &Bar));
            CHECK(Logo.Width <= 162 && Logo.Height <= 135);
            CHECK(Logo.Y + Logo.Height / 2 <= Height / 3);
            CHECK(Bar.Y >= Logo.Y + Logo.Height && Bar.Y + Bar.Height <= Height);
            CHECK(Bar.X + Bar.Width <= Width);
            CHECK(InbvStartupFilledWidth(Bar.Width, 0) == 0);
            CHECK(InbvStartupFilledWidth(Bar.Width, 10000) == Bar.Width);
        }
        CHECK(!InbvStartupRoundedPixel(80, 10, 0, 0));
        CHECK(InbvStartupRoundedPixel(80, 10, 40, 0));
        CHECK(!InbvStartupRoundedPixel(0, 10, 0, 0));
        CHECK(INBV_STARTUP_FILL_GRAY > INBV_STARTUP_TRACK_GRAY);
    }

    for (i = 0; i < RTL_NUMBER_OF(Stored); i++)
    {
        Choose(0, Stored[i]);
        CHECK(!strcmp(Options, Stored[i]));

        Choose(BM_PROFILE_VERBOSE_BOOT, Stored[i]);
        CHECK(Count("VERBOSEBOOT") == 1 && Count("BOOTLOG") == 1 && Count("NODEBUG") == 1);
        CHECK(!Count("DEBUG") && !Count("DEBUGPORT="));
        CHECK(!Count("LOCAL_BROADCAST=") && !Count("local_broadcast="));
        CHECK(!Count("CRASH_RELAY=") && !Count("crash_relay="));

        Choose(BM_PROFILE_SETUP_MESSAGES, Stored[i]);
        CHECK(Count("SETUPMESSAGES") == 1 && Count("NODEBUG") == 1);
        CHECK(!Count("VERBOSEBOOT") && !Count("DEBUG") && !Count("DEBUGPORT="));
        CHECK(!Count("LOCAL_BROADCAST=") && !Count("CRASH_RELAY="));

        Choose(BM_PROFILE_DEBUGGING, Stored[i]);
        CHECK(Count("DEBUGPORT=NET") == 1);
        CHECK(Count("LOCAL_BROADCAST=1") == 1 && Count("LOCAL_BROADCAST=") == 1);
        CHECK(Count("CRASH_RELAY=1") == 1 && Count("CRASH_RELAY=") == 1);

        Choose(BM_PROFILE_ISOLATED_DEBUGGING, Stored[i]);
        CHECK(Count("DEBUGPORT=NET") == 1);
        CHECK(Count("LOCAL_BROADCAST=1") == 1 && Count("LOCAL_BROADCAST=") == 1);
        CHECK(!Count("CRASH_RELAY="));

#ifdef REMOTE_ASSISTANCE
        Choose(BM_PROFILE_REMOTE_DEBUGGING, Stored[i]);
        CHECK(Count("DEBUG") && Count("DEBUGPORT=NET") == 1);
        CHECK(!Count("LOCAL_BROADCAST=") && !Count("local_broadcast="));
        CHECK(!Count("CRASH_RELAY=") && !Count("crash_relay="));
        CHECK(!i || Count("KDWATCHDOG=0") == 1);
#endif
    }

    Choose(0, "/verboseboot\tDEBUGPORT=NET DEBUG CRASHDEBUG BREAK SOS NOGUIBOOT DEBUGGER=WINDBG SAFEBOOT:MINIMAL");
    CHECK(Count("VERBOSEBOOT") == 1 && Count("NODEBUG") == 1 && Count("BOOTLOG") == 1);
    CHECK(!Count("DEBUGPORT=") && !Count("DEBUGGER=") && !Count("CRASHDEBUG") && !Count("BREAK"));
    CHECK(!Count("SOS") && !Count("NOGUIBOOT") && Count("SAFEBOOT:MINIMAL") == 1);
    Choose(BM_PROFILE_SETUP_MESSAGES, "VERBOSEBOOT DEBUG DEBUGPORT=NET NOGUIBOOT SOS");
    CHECK(Count("SETUPMESSAGES") == 1 && Count("NODEBUG") == 1);
    CHECK(!Count("VERBOSEBOOT") && !Count("DEBUG") && !Count("NOGUIBOOT") && !Count("SOS"));
    Choose(0, "NOTVERBOSEBOOT VERBOSEBOOT=0");
    CHECK(!OsVerboseBootRequested(Options) && !strcmp(Options, "NOTVERBOSEBOOT VERBOSEBOOT=0"));
    Choose(BM_PROFILE_DEBUGGING, "/verboseboot BOOTLOG NODEBUG");
    CHECK(!OsVerboseBootRequested(Options) && Count("DEBUG") == 1);
    {
        BM_STARTUP Startup = {0};
        Startup.Profile = BM_PROFILE_VERBOSE_BOOT;
        Startup.LastStartFailed = TRUE;
        strcpy(Options, "BOOTLOG NODEBUG VERBOSEBOOT");
        CHECK(AppendBootTimeOptions(Options, sizeof(Options), &Startup));
        CHECK(Count("LASTSTARTFAILED") == 1 && Count("VERBOSEBOOT") == 1 && Count("BOOTLOG") == 1);
        strcpy(Options, "unchanged");
        CHECK(!AppendBootTimeOptions(Options, 16, &Startup));
        CHECK(!strcmp(Options, "unchanged"));
    }

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
