/*
 * PROJECT:     LiberNT Boot Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Startup settings and diagnostic boot options
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winload.h"
#include <libernt/verboseboot.h>

static const struct
{
    PCSTR Options;
    PCSTR Remove;
} StartupProfiles[] =
{
    {NULL, NULL},
    {"DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 CRASH_RELAY=1", "/VERBOSEBOOT/NODEBUG/DEBUGPORT=NET/DEBUGPORT=COM1/DEBUGPORT=FILE/DEBUGPORT=SCREEN/LOCAL_BROADCAST=/CRASH_RELAY="},
#ifdef REMOTE_ASSISTANCE
    {"DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=SCREEN", "/VERBOSEBOOT/NODEBUG/DEBUGPORT=NET/DEBUGPORT=COM1/DEBUGPORT=SCREEN/LOCAL_BROADCAST=/CRASH_RELAY="},
#else
    {NULL, NULL},
#endif
    {"DEBUG DEBUGPORT=NET DEBUGPORT=COM1 DEBUGPORT=FILE DEBUGPORT=SCREEN LOCAL_BROADCAST=1 SANPOLICY=OFFLINEALL", "/VERBOSEBOOT/NODEBUG/DEBUGPORT=NET/DEBUGPORT=COM1/DEBUGPORT=FILE/DEBUGPORT=SCREEN/LOCAL_BROADCAST=/CRASH_RELAY=/SANPOLICY="},
    {"SAFEBOOT:MINIMAL", "/SAFEBOOT:"},
    {"SAFEBOOT:NETWORK", "/SAFEBOOT:"},
    {"VERBOSEBOOT BOOTLOG NODEBUG", "/VERBOSEBOOT/BOOTLOG/NODEBUG/DEBUG/DEBUG=/DEBUGPORT=/DEBUGGER=/CRASHDEBUG/BREAK/LOCAL_BROADCAST=/CRASH_RELAY=/NOGUIBOOT/SOS"},
    {"SETUPMESSAGES NODEBUG", "/SETUPMESSAGES/NODEBUG/VERBOSEBOOT/NOGUIBOOT/SOS/DEBUG/DEBUG=/DEBUGPORT=/DEBUGGER=/CRASHDEBUG/BREAK/LOCAL_BROADCAST=/CRASH_RELAY="}
};

C_ASSERT(RTL_NUMBER_OF(StartupProfiles) == BM_PROFILE_SETUP_MESSAGES + 1);

static
BOOLEAN
StartupOptionMatches(
    _In_ PCSTR Option,
    _In_ SIZE_T OptionLength,
    _In_ PCSTR Remove)
{
    PCSTR Name, End;
    SIZE_T Length;

    while (OptionLength != 0 && *Option == '/')
    {
        ++Option;
        --OptionLength;
    }

    for (Name = Remove; *Name == '/'; Name = End)
    {
        Name++;
        End = strchr(Name, '/');
        if (!End)
            End = Name + strlen(Name);

        Length = End - Name;
        if (Length == 0 || Length > OptionLength)
            continue;

        if (_strnicmp(Option, Name, Length) == 0 &&
            (Length == OptionLength || Name[Length - 1] == '=' || Name[Length - 1] == ':'))
        {
            return TRUE;
        }
    }

    return FALSE;
}

static
BOOLEAN
StartupUpdateOptions(
    _Inout_updates_z_(Size) PSTR Options,
    _In_ SIZE_T Size,
    _In_opt_ PCSTR Add,
    _In_opt_ PCSTR Remove)
{
    PSTR Read = Options;
    PSTR Write = Options;
    PSTR End;

    while (Remove && *Read)
    {
        while (*Read == ' ' || *Read == '\t')
            Read++;

        End = Read;
        while (*End && *End != ' ' && *End != '\t')
            End++;

        if (End != Read && !StartupOptionMatches(Read, End - Read, Remove))
        {
            if (Write != Options)
                *Write++ = ' ';

            RtlMoveMemory(Write, Read, End - Read);
            Write += End - Read;
        }

        Read = End;
    }

    if (Remove)
        *Write = ANSI_NULL;

    if (Add)
    {
        SIZE_T Existing = strlen(Options);
        SIZE_T Required = strlen(Add) + (Existing != 0);

        /* Never boot a partially appended diagnostic profile. */
        if (Existing >= Size || Required >= Size - Existing)
            return FALSE;

        if (Existing != 0)
            RtlStringCbCatA(Options, Size, " ");

        RtlStringCbCatA(Options, Size, Add);
    }

    return TRUE;
}

BOOLEAN
AppendBootTimeOptions(
    _Inout_updates_z_(BootOptionsSize) PSTR BootOptions,
    _In_ SIZE_T BootOptionsSize,
    _In_ PBM_STARTUP Startup)
{
    if (BootOptionsSize < sizeof(CHAR))
        return FALSE;

    if (Startup->Profile != 0 && Startup->Profile < RTL_NUMBER_OF(StartupProfiles))
    {
        if (!StartupUpdateOptions(BootOptions,
                                  BootOptionsSize,
                                  StartupProfiles[Startup->Profile].Options,
                                  StartupProfiles[Startup->Profile].Remove))
            return FALSE;
    }

    if (Startup->Profile != BM_PROFILE_VERBOSE_BOOT && OsVerboseBootRequested(BootOptions))
    {
        if (!StartupUpdateOptions(BootOptions, BootOptionsSize,
                                  StartupProfiles[BM_PROFILE_VERBOSE_BOOT].Options,
                                  StartupProfiles[BM_PROFILE_VERBOSE_BOOT].Remove))
            return FALSE;
    }

    if (Startup->LastStartFailed)
        return StartupUpdateOptions(BootOptions, BootOptionsSize, "LASTSTARTFAILED", "/LASTSTARTFAILED");

    return TRUE;
}
