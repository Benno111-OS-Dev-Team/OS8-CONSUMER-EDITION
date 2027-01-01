/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The live system's setup succeeds only after starting its installer-first launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The host C library has its own timeval */
#define timeval setup_timeval
#include "live_setup_head.h"
#undef timeval
#include <lmcons.h>
#include <userenv.h>
#include <libernt/liveinstall.h>
#define NDEBUG
#include <debug.h>

static BOOL InstallOk, LauncherStarts;
static int LaunchersStarted, Reboots;
static BOOL InstallerFirst;

HINF hSysSetupInf;

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { return 0; }
DWORD WINAPI GetLastError(VOID) { return ERROR_GEN_FAILURE; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
static VOID PreprocessUnattend(VOID) {}
static BOOL CommonInstall(VOID) { return InstallOk; }
static BOOL GetPreinstallUserName(PWSTR UserName, DWORD cchUserName) { return FALSE; }
static VOID StartServiceAccountServices(VOID) {}
static VOID InstallPrinters(VOID) {}
static VOID LoadSystemProfile(VOID) {}
static VOID ScheduleFirstBootSetup(VOID) {}
static LONG EndSystemSetup(VOID) { return ERROR_SUCCESS; }
BOOL InitializeProgramFilesDir(VOID) { return TRUE; }
VOID CreateMachineGuid(VOID) {}
VOID CreateSystemIdSeed(BOOL AllowFirmwareWrite) {}
VOID InstallLiveCDPrivileges(VOID) {}
BOOL InstallNetworkComponent(PWSTR pszComponentId, BOOL bOffline) { return TRUE; }
DWORD WINAPI SetupStartService(LPCWSTR lpServiceName, BOOL bWait) { return ERROR_SUCCESS; }
BOOL WINAPI SetupInstallFromInfSectionW(HWND Owner, HINF Inf, PCWSTR Section, UINT Flags, HKEY Key, PCWSTR Source,
                                        UINT CopyFlags, PSP_FILE_CALLBACK_W Callback, PVOID Context,
                                        HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
    return TRUE;
}
VOID WINAPI SetupCloseInfFile(HINF Inf) {}
BOOL WINAPI OpenProcessToken(HANDLE Process, DWORD Access, PHANDLE Token) { return FALSE; }
BOOL WINAPI CreateProcessW(LPCWSTR Application, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES ProcessAttributes,
                           LPSECURITY_ATTRIBUTES ThreadAttributes, BOOL Inherit, DWORD Flags, LPVOID Environment,
                           LPCWSTR Directory, LPSTARTUPINFOW StartupInfo, LPPROCESS_INFORMATION Information)
{
    static const WCHAR Expected[] = L"userinit.exe " OS_SETUP_LIVE_ARGUMENT;
    SIZE_T Index = 0;
    if (!LauncherStarts)
        return FALSE;
    LaunchersStarted++;
    if (CommandLine)
    {
        while (Expected[Index] && CommandLine[Index] == Expected[Index])
            ++Index;
        InstallerFirst = Expected[Index] == 0 && CommandLine[Index] == 0;
    }
    Information->hProcess = (HANDLE)2;
    Information->hThread = (HANDLE)3;
    return TRUE;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
int WINAPI MessageBoxW(HWND Window, LPCWSTR Text, LPCWSTR Caption, UINT Type) { return IDOK; }
BOOL WINAPI pSetupEnablePrivilege(LPCWSTR Privilege, BOOL Enable) { return TRUE; }
BOOL WINAPI ExitWindowsEx(UINT Flags, DWORD Reason) { Reboots++; return TRUE; }

#include "live_setup_code.h"

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

static DWORD Run(BOOL Install, BOOL Shell)
{
    InstallOk = Install;
    LauncherStarts = Shell;
    LaunchersStarted = Reboots = 0;
    InstallerFirst = FALSE;
    return InstallLiveCD();
}

int main(void)
{
    CHECK(Run(TRUE, TRUE) == ERROR_SUCCESS, "the live setup failed although it started userinit");
    CHECK(LaunchersStarted == 1, "the live setup did not start userinit");
    CHECK(InstallerFirst, "userinit must be launched in installer-first mode");
    CHECK(Reboots == 0, "the live setup restarted after starting userinit");
    CHECK(Run(FALSE, TRUE) != ERROR_SUCCESS, "the live setup succeeded although its installation failed");
    CHECK(LaunchersStarted == 0, "the live setup started userinit after its installation failed");
    CHECK(Reboots == 1, "the live setup did not restart after its installation failed");
    CHECK(Run(TRUE, FALSE) != ERROR_SUCCESS, "the live setup succeeded although userinit did not start");
    CHECK(Reboots == 1, "the live setup did not restart when userinit did not start");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
