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
