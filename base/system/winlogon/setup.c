/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Winlogon
 * FILE:            base/system/winlogon/setup.c
 * PURPOSE:         Setup support functions
 * PROGRAMMERS:     Eric Kohl
 */

/* INCLUDES *****************************************************************/

#include "winlogon.h"

/* FUNCTIONS ****************************************************************/

DWORD
GetSetupType(VOID)
{
    DWORD dwError;
    HKEY hKey;
    DWORD dwType;
    DWORD dwSize;
    DWORD dwSetupType;

    TRACE("GetSetupType()\n");

    /* Open key */
    dwError = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            L"SYSTEM\\Setup",
                            0,
                            KEY_QUERY_VALUE,
                            &hKey);
    if (dwError != ERROR_SUCCESS)
        return 0;

    /* Read key */
    dwSize = sizeof(DWORD);
    dwError = RegQueryValueExW(hKey,
                               L"SetupType",
                               NULL,
                               &dwType,
                               (LPBYTE)&dwSetupType,
                               &dwSize);

    /* Close key, and check if returned values are correct */
    RegCloseKey(hKey);
    if (dwError != ERROR_SUCCESS || dwType != REG_DWORD || dwSize != sizeof(DWORD))
        return 0;

    TRACE("GetSetupType() returns %lu\n", dwSetupType);
    return dwSetupType;
}


BOOL
IsLiveSystem(VOID)
{
    PWSTR Options = NULL, Option, Next;
    DWORD Type, Size = 0;
    BOOL Live = FALSE;
    HKEY hKey;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
        return FALSE;

    if (RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, NULL, &Size) == ERROR_SUCCESS && Type == REG_SZ)
        Options = HeapAlloc(GetProcessHeap(), 0, Size + sizeof(WCHAR));
    if (Options && RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, (LPBYTE)Options, &Size) == ERROR_SUCCESS &&
        Type == REG_SZ)
    {
        Options[Size / sizeof(WCHAR)] = UNICODE_NULL;
        for (Option = Options; Option && !Live; Option = Next)
        {
            Next = wcschr(Option, L' ');
            if (Next)
                *Next++ = UNICODE_NULL;
            Live = (_wcsicmp(Option, L"MININT") == 0);
        }
    }
    RegCloseKey(hKey);

    if (Options)
        HeapFree(GetProcessHeap(), 0, Options);
    TRACE("IsLiveSystem() returns %d\n", Live);
    return Live;
}


static
DWORD
WINAPI
RunSetupThreadProc(
    IN LPVOID lpParameter)
{
    PROCESS_INFORMATION ProcessInformation;
    STARTUPINFOW StartupInfo;
    WCHAR Shell[MAX_PATH];
    WCHAR CommandLine[MAX_PATH];
    BOOL Result;
    DWORD dwError;
    HKEY hKey;
    DWORD dwType;
    DWORD dwSize;
    DWORD dwExitCode;
    BOOL InteractiveFirstBoot;

    TRACE("RunSetup() called\n");

RetrySetup:
    /* Open key */
    dwError = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            L"SYSTEM\\Setup",
                            0,
                            KEY_QUERY_VALUE,
                            &hKey);
    if (dwError != ERROR_SUCCESS)
        return FALSE;

    /* Read key */
    dwSize = sizeof(Shell) - sizeof(WCHAR);
    dwError = RegQueryValueExW(hKey,
                               L"CmdLine",
                               NULL,
                               &dwType,
                               (LPBYTE)Shell,
                               &dwSize);
    RegCloseKey(hKey);
    if (dwError != ERROR_SUCCESS)
        return FALSE;

    /* Finish string */
    Shell[dwSize / sizeof(WCHAR)] = UNICODE_NULL;

    /* Expand string (if applicable) */
    if (dwType == REG_EXPAND_SZ)
    {
        dwSize = ExpandEnvironmentStringsW(Shell, CommandLine, ARRAYSIZE(CommandLine));
        if (!dwSize || dwSize > ARRAYSIZE(CommandLine))
            return FALSE;
    }
    else if (dwType == REG_SZ)
        wcscpy(CommandLine, Shell);
    else
        return FALSE;

    InteractiveFirstBoot = (wcsstr(CommandLine, L"/firstboot") != NULL);
    TRACE("Should run '%s' now\n", debugstr_w(CommandLine));

    SwitchDesktop(WLSession->ApplicationDesktop);
    RemoveStatusMessage(WLSession);

    /* Start process */
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpReserved = NULL;
    StartupInfo.lpDesktop = L"WinSta0\\Default";
    StartupInfo.lpTitle = NULL;
    StartupInfo.dwFlags = 0;
    StartupInfo.cbReserved2 = 0;
    StartupInfo.lpReserved2 = 0;

    Result = CreateProcessW(NULL,
                            CommandLine,
                            NULL,
                            NULL,
                            FALSE,
                            DETACHED_PROCESS,
                            NULL,
                            NULL,
                            &StartupInfo,
                            &ProcessInformation);
    if (!Result)
    {
        TRACE("Failed to run setup process\n");
        if (InteractiveFirstBoot)
            goto IncompleteSetup;
        SwitchDesktop(WLSession->WinlogonDesktop);
        return FALSE;
    }

    /* Wait for process termination */
    WaitForSingleObject(ProcessInformation.hProcess, INFINITE);

    Result = GetExitCodeProcess(ProcessInformation.hProcess, &dwExitCode);

    /* Close handles */
    CloseHandle(ProcessInformation.hThread);
    CloseHandle(ProcessInformation.hProcess);

    /* Live setup exits after launching userinit, which owns the installer/desktop handoff. */
    if (WLSession->LiveSystem && Result && dwExitCode == ERROR_SUCCESS)
        ReportBootOk();

    // SwitchDesktop(WLSession->WinlogonDesktop);

    if (InteractiveFirstBoot && Result &&
        dwExitCode == ERROR_SUCCESS_REBOOT_REQUIRED && GetSetupType() != 0)
    {
        ReportBootOk();
        PostMessageW(WLSession->SASWindow, WL_WM_SETUP_REBOOT, 0, 0);
        return TRUE;
    }

    if (GetSetupType() == 0)
        PostMessageW(WLSession->SASWindow, WL_WM_SETUP_DONE, 0, 0);
    else if (InteractiveFirstBoot)
    {
IncompleteSetup:
        /* Keep the pre-logon setup gate closed after cancellation or failure. */
        if (MessageBoxW(NULL, L"First boot setup is incomplete. Select Retry to reopen setup, or Cancel to restart the computer.",
                        L"OS Setup", MB_RETRYCANCEL | MB_ICONWARNING | MB_SETFOREGROUND) == IDRETRY)
            goto RetrySetup;
        if (!ExitWindowsEx(EWX_REBOOT, SHTDN_REASON_MAJOR_OPERATINGSYSTEM | SHTDN_REASON_MINOR_INSTALLATION))
            goto RetrySetup;
    }

    TRACE ("RunSetup() done\n");

    return TRUE;
}


BOOL
RunSetup(VOID)
{
    HANDLE hThread;

    hThread = CreateThread(NULL,
                           0,
                           RunSetupThreadProc,
                           NULL,
                           0,
                           NULL);
    if (hThread != NULL)
        CloseHandle(hThread);

    return hThread != NULL;
}

/* EOF */
