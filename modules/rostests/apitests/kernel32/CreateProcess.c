/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test spoiling of StaticUnicodeString by CreateProcessA
 * PROGRAMMERS:     Mark Jansen
 */

#include "precomp.h"

#include <ndk/rtlfuncs.h>
#include <ndk/psfuncs.h>

/* A child started with nothing to shim still gets its shim data before it runs */
static void Test_ShimDataPresent(void)
{
    CHAR Path[MAX_PATH];
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    PROCESS_BASIC_INFORMATION Basic;
    MEMORY_BASIC_INFORMATION Region;
    PEB Peb;
    SIZE_T Read;
    NTSTATUS Status;
    BOOL Ret;

    SetEnvironmentVariableA("__COMPAT_LAYER", NULL);
    GetModuleFileNameA(NULL, Path, RTL_NUMBER_OF(Path));
    Ret = CreateProcessA(Path, "kernel32_apitest.exe --not-a-test", NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi);
    ok(Ret, "CreateProcessA failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    Status = NtQueryInformationProcess(pi.hProcess, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Ret = ReadProcessMemory(pi.hProcess, Basic.PebBaseAddress, &Peb, sizeof(Peb), &Read);
        ok(Ret, "ReadProcessMemory failed with %lu\n", GetLastError());
        if (Ret)
        {
            ok(Peb.pShimData != NULL, "the child has no shim data\n");
            if (Peb.pShimData != NULL)
            {
                ok(VirtualQueryEx(pi.hProcess, Peb.pShimData, &Region, sizeof(Region)) == sizeof(Region), "VirtualQueryEx failed with %lu\n", GetLastError());
                ok_hex(Region.State, MEM_COMMIT);
                ok_hex(Region.Protect, PAGE_READWRITE);
            }
        }
    }

    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

static void Test_ExtendedStartup(void)
{
    WCHAR Path[MAX_PATH], CommandLine[] = L"kernel32_apitest.exe --not-a-test";
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE Event = NULL, Job = NULL, ChildEvent = NULL;
    SIZE_T Size = 0, Read;
    PROCESS_BASIC_INFORMATION Basic;
    RTL_USER_PROCESS_PARAMETERS Params;
    PEB Peb;
    BOOL Ret, InJob = FALSE;
    NTSTATUS Status;

    ZeroMemory(&si, sizeof(si));
    si.StartupInfo.cb = sizeof(si);
    Event = CreateEventW(&sa, TRUE, FALSE, NULL);
    Job = CreateJobObjectW(NULL, NULL);
    ok(Event != NULL && Job != NULL, "event/job creation failed %lu\n", GetLastError());
    if (!Event || !Job)
        goto Cleanup;

    InitializeProcThreadAttributeList(NULL, 2, 0, &Size);
    if (!Size)
        goto Cleanup;
    si.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!si.lpAttributeList)
        goto Cleanup;
    Ret = InitializeProcThreadAttributeList(si.lpAttributeList, 2, 0, &Size);
    ok(Ret, "attribute list initialization failed %lu\n", GetLastError());
    if (!Ret)
        goto Cleanup;

    Ret = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                    &Event, sizeof(Event), NULL, NULL);
    ok(Ret, "handle-list attribute failed %lu\n", GetLastError());
    if (!Ret)
        goto DeleteList;

    Ret = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                    &Job, sizeof(Job), NULL, NULL);
    ok(Ret, "job-list attribute failed %lu\n", GetLastError());
    if (!Ret)
        goto DeleteList;

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    Ret = CreateProcessW(Path, CommandLine, NULL, NULL, TRUE,
                         CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                         NULL, NULL, &si.StartupInfo, &pi);
    ok(Ret, "extended CreateProcess failed %lu\n", GetLastError());
    if (Ret)
    {
        Ret = IsProcessInJob(pi.hProcess, Job, &InJob);
        ok(Ret && InJob, "child was not placed into the requested job\n");
        Ret = DuplicateHandle(pi.hProcess, Event, GetCurrentProcess(), &ChildEvent,
                              0, FALSE, DUPLICATE_SAME_ACCESS);
        ok(Ret, "explicit IPC handle was not inherited %lu\n", GetLastError());
        if (ChildEvent)
            CloseHandle(ChildEvent);

        Status = NtQueryInformationProcess(pi.hProcess, ProcessBasicInformation,
                                           &Basic, sizeof(Basic), NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status) &&
            ReadProcessMemory(pi.hProcess, Basic.PebBaseAddress, &Peb, sizeof(Peb), &Read))
        {
            Ret = ReadProcessMemory(pi.hProcess, Peb.ProcessParameters,
                                    &Params, sizeof(Params), &Read);
            ok(Ret, "could not read child parameters %lu\n", GetLastError());
            if (Ret)
                ok(Params.CurrentDirectory.Handle == NULL,
                   "unlisted directory handle %p in child parameters\n",
                   Params.CurrentDirectory.Handle);
        }

        TerminateProcess(pi.hProcess, 0);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

DeleteList:
    DeleteProcThreadAttributeList(si.lpAttributeList);
Cleanup:
    if (si.lpAttributeList)
        HeapFree(GetProcessHeap(), 0, si.lpAttributeList);
    if (Job)
        CloseHandle(Job);
    if (Event)
        CloseHandle(Event);
}

START_TEST(CreateProcess)
{
    PUNICODE_STRING StaticString;
    UNICODE_STRING CompareString;
    BOOL Process;
    STARTUPINFO si = {0};
    PROCESS_INFORMATION pi = {0};
    LONG Result;

    StaticString = &NtCurrentTeb()->StaticUnicodeString;
    RtlInitUnicodeString(&CompareString, L"--sentinel--");
    RtlCopyUnicodeString(StaticString, &CompareString);

    si.cb = sizeof(si);
    Process = CreateProcessA("ApplicationName", "CommandLine", NULL, NULL, FALSE, 0, NULL, "CurrentDir", &si, &pi);
    ok_int(Process, 0);

    Result = RtlCompareUnicodeString(StaticString, &CompareString, TRUE);
    ok(!Result, "Expected %s to equal %s\n",
       wine_dbgstr_wn(StaticString->Buffer, StaticString->Length / sizeof(WCHAR)),
       wine_dbgstr_wn(CompareString.Buffer, CompareString.Length / sizeof(WCHAR)));

    Test_ShimDataPresent();
    Test_ExtendedStartup();
}
