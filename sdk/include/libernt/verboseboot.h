/*
 * PROJECT:     LiberNT
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Local verbose startup option shared by the loader and kernel
 */

#pragma once

static inline BOOLEAN
OsVerboseBootRequested(PCSTR Options)
{
    PCSTR End;
    while (Options && *Options)
    {
        while (*Options == ' ' || *Options == '\t' || *Options == '/')
            ++Options;
        End = Options;
        while (*End && *End != ' ' && *End != '\t')
            ++End;
        if (End - Options == 11 && !_strnicmp(Options, "VERBOSEBOOT", 11))
            return TRUE;
        Options = End;
    }
    return FALSE;
}


static inline BOOLEAN
OsVerboseBootRequestedWide(PCWSTR Options, ULONG Chars)
{
    ULONG Start, i = 0;
    while (Options && i < Chars && Options[i])
    {
        while (i < Chars && (Options[i] == L' ' || Options[i] == L'\t' || Options[i] == L'/'))
            ++i;
        Start = i;
        while (i < Chars && Options[i] && Options[i] != L' ' && Options[i] != L'\t')
            ++i;
        if (i - Start == 11 && !_wcsnicmp(Options + Start, L"VERBOSEBOOT", 11))
            return TRUE;
        if (Start == i)
            break;
    }
    return FALSE;
}

static inline BOOLEAN
OsSetupMessagesRequested(PCSTR Options)
{
    PCSTR End;
    while (Options && *Options)
    {
        while (*Options == ' ' || *Options == '\t' || *Options == '/')
            ++Options;
        End = Options;
        while (*End && *End != ' ' && *End != '\t')
            ++End;
        if (End - Options == 13 && !_strnicmp(Options, "SETUPMESSAGES", 13))
            return TRUE;
        Options = End;
    }
    return FALSE;
}

static inline BOOLEAN
OsSetupMessagesRequestedWide(PCWSTR Options, ULONG Chars)
{
    ULONG Start, i = 0;
    while (Options && i < Chars && Options[i])
    {
        while (i < Chars && (Options[i] == L' ' || Options[i] == L'\t' || Options[i] == L'/'))
            ++i;
        Start = i;
        while (i < Chars && Options[i] && Options[i] != L' ' && Options[i] != L'\t')
            ++i;
        if (i - Start == 13 && !_wcsnicmp(Options + Start, L"SETUPMESSAGES", 13))
            return TRUE;
        if (Start == i)
            break;
    }
    return FALSE;
}
