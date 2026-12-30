/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Media upgrade eligibility and staging failure paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int BOOL, HKEY;
typedef unsigned long DWORD, ULONG;
typedef unsigned short WORD;
typedef wchar_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;

#define TRUE 1
#define FALSE 0
#define VOID void
#define MAX_PATH 260
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define FAILED(v) ((v) < 0)
#define SUCCEEDED(v) ((v) >= 0)
#define ERROR_SUCCESS 0
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_INVALID_DATA 13
#define ERROR_BAD_EXE_FORMAT 193
#define ERROR_ALREADY_EXISTS 183
#define ERROR_CRC 23
#define ERROR_ACCESS_DENIED 5
#define UNICODE_NULL L'\0'
#define FILE_ATTRIBUTE_HIDDEN 2
#define FILE_ATTRIBUTE_SYSTEM 4
#define FILE_ATTRIBUTE_NORMAL 128
#define FirmwareTypeBios 1
#define FirmwareTypeUefi 2
#define IDS_HOST_STEP_STAGE 1
#define HOST_SHA256_CHARS 65
#define HOST_VERSION_CHARS 128
#define UPDATE_ID_CHARS 39
#define UPDATE_STAGE_DIRECTORY L"$LiberNT.~BT"
#define UPDATE_STAGE_LOADER L"winload.efi"
#define UPDATE_STAGE_LOADER_PCAT L"winload.exe"
#define UPDATE_STAGE_REQUEST L"upgrade.ini"
#define HOST_IMAGE_PATH L"\\$LiberNT.~BT\\OS8.iso"
#define UPGRADE_INVENTORY_PATH L"inventory.txt"
#define HOST_SETUP_DESCRIPTION L"OS Setup"

#include "../../../base/setup/libernt/upgrade_policy.h"

typedef struct { PCWSTR DeviceName; } HOST_PARTITION, *PHOST_PARTITION;
static struct
{
    HOST_PARTITION LiberNT[1];
    int Firmware;
    WORD Machine;
    PCWSTR SourceVersion;
    ULONG SourceBuild;
} Host = { { { L"disk" } }, FirmwareTypeUefi, 0x8664, L"OS 8 test", 102 };

enum FAILURE { None, Existing, Copy, Inventory, Machine, Completion, Add, Record, Rollback };
static enum FAILURE Failure;
static BOOL Created, InstalledEntry, CompletionEnabled;
static int Copies, Extracted, EntryAttempts, Rollbacks, Removed;
static PCWSTR ExpectedLoader;

static int StringCchPrintfW(PWSTR dst, size_t count, PCWSTR fmt, ...)
{
    WCHAR NewFmt[128];
    size_t i = 0, j = 0;
    int Result;
    va_list Args;
    /* Windows wide printf interprets %s as a wide string. */
    while (fmt[i])
    {
        if (fmt[i] == L'%' && fmt[i + 1] == L's')
        {
            NewFmt[j++] = L'%';
            NewFmt[j++] = L'l';
            NewFmt[j++] = L's';
            i += 2;
        }
        else
            NewFmt[j++] = fmt[i++];
    }
    NewFmt[j] = 0;
    va_start(Args, fmt);
    Result = vswprintf(dst, count, NewFmt, Args);
    va_end(Args);
    return Result;
}

static BOOL HostPath(PCWSTR Device, PCWSTR Relative, PWSTR Path)
{
    return swprintf(Path, MAX_PATH, L"%ls%ls", Device, Relative ? Relative : L"") >= 0;
}
static void SetStep(int Step) { (void)Step; }
static DWORD OpenRunningUpgradeStore(HKEY *Store) { *Store = 1; return 0; }
static void RegCloseKey(HKEY Store) { assert(Store == 1); }
static DWORD CreateFreshStageDirectory(PCWSTR Path)
{
    (void)Path;
    if (Failure == Existing)
        return ERROR_ALREADY_EXISTS;
    Created = TRUE;
    return 0;
}
static void SetFileAttributesW(PCWSTR Path, DWORD Attributes) { (void)Path; (void)Attributes; }
static DWORD CopyAndCheckImage(PHOST_PARTITION Partition, PWSTR Hash)
{
    assert(Partition == &Host.LiberNT[0] && Created);
    ++Copies;
    wcscpy(Hash, L"verified");
    return Failure == Copy ? ERROR_CRC : 0;
}
static DWORD ExtractImageFile(PCWSTR Image, PCWSTR Source, PCWSTR Destination)
{
    (void)Image;
    ++Extracted;
    if (Extracted == 2)
    {
        assert(wcsstr(Source, ExpectedLoader));
        assert(wcsstr(Destination, ExpectedLoader));
    }
    return 0;
}
static BOOL ReadInventoryVersion(PCWSTR Path, PWSTR Version, size_t Count)
{
    (void)Path;
    (void)Count;
    wcscpy(Version, Failure == Inventory ? L"different media" : Host.SourceVersion);
    return TRUE;
}
static ULONG ReadInventoryBuild(PCWSTR Path) { (void)Path; return Host.SourceBuild; }
static void DeleteFileW(PCWSTR Path) { (void)Path; assert(!InstalledEntry); }
static BOOL GetKernelMachine(PCWSTR Path, WORD *Value)
{
    assert(wcsstr(Path, ExpectedLoader));
    *Value = Failure == Machine ? 0x14c : Host.Machine;
    return TRUE;
}
static DWORD HostWriteUpgradeRequest(PHOST_PARTITION Partition, PCWSTR Key, PCWSTR Value)
{
    (void)Partition;
    (void)Value;
    if ((Failure == Record || Failure == Rollback) && wcscmp(Key, L"Entry") == 0)
        return ERROR_ACCESS_DENIED;
    return 0;
}
static DWORD SetRunningCompletionCommand(BOOL Enable)
{
    CompletionEnabled = Enable;
    return Enable && Failure == Completion ? ERROR_ACCESS_DENIED : 0;
}
static DWORD AddBcdUpgradeEntry(HKEY Store, PCWSTR Description, PCWSTR Loader, PCWSTR Image,
                               PCWSTR Hash, PCWSTR Volume, PWSTR Id, PWSTR Default)
{
    (void)Store; (void)Description; (void)Image; (void)Volume;
    assert(CompletionEnabled && wcscmp(Hash, L"verified") == 0 && wcsstr(Loader, ExpectedLoader));
    ++EntryAttempts;
    InstalledEntry = TRUE;
    wcscpy(Id, L"entry");
    wcscpy(Default, L"previous");
    return Failure == Add ? ERROR_ACCESS_DENIED : 0;
}
static DWORD RemoveBcdUpgradeEntries(HKEY Store, PCWSTR Loader, PCWSTR Default)
{
    (void)Store;
    assert(wcsstr(Loader, ExpectedLoader) && wcscmp(Default, L"previous") == 0);
    ++Rollbacks;
    if (Failure == Rollback)
        return ERROR_ACCESS_DENIED;
    InstalledEntry = FALSE;
    return 0;
}
static void RemoveDirectoryW(PCWSTR Path)
{
    (void)Path;
    assert(!InstalledEntry && Created);
    ++Removed;
    Created = FALSE;
}
static void HostLog(PCWSTR Format, ...) { (void)Format; }

#include "media_upgrade_stage.h"

static void CheckStage(enum FAILURE Mode, int Firmware, DWORD Expected)
{
    Failure = Mode;
    Host.Firmware = Firmware;
    ExpectedLoader = Firmware == FirmwareTypeBios ? UPDATE_STAGE_LOADER_PCAT : UPDATE_STAGE_LOADER;
    Created = InstalledEntry = CompletionEnabled = FALSE;
    Copies = Extracted = EntryAttempts = Rollbacks = Removed = 0;
    assert(PrepareRunningUpgradeLocked() == Expected);
    if (Mode == None)
        assert(Created && InstalledEntry && CompletionEnabled && EntryAttempts == 1 && !Removed);
    else if (Mode == Existing)
        assert(!Copies && !EntryAttempts && !Removed);
    else if (Mode == Rollback)
        assert(Created && InstalledEntry && CompletionEnabled && Rollbacks == 1 && !Removed);
    else
    {
        assert(!Created && !InstalledEntry && !CompletionEnabled && Removed == 1);
        assert(Rollbacks == (Mode == Add || Mode == Record));
        assert(EntryAttempts == (Mode == Add || Mode == Record));
    }
}

int main(void)
{
    assert(UpgradeProductFromName(L"OS") == UpgradeProductOS8);
    assert(UpgradeProductFromName(L"OS Operating System") == UpgradeProductOS8);
    assert(UpgradeProductFromName(L"OS 8 Operating System") == UpgradeProductOS8);
    assert(UpgradeProductFromName(L"LiberNT Operating System") == UpgradeProductLiberNT);
    assert(UpgradeProductFromName(L"LiberNT") == UpgradeProductLiberNT);
    assert(UpgradeProductFromName(L"OS 8") == UpgradeProductOS8);
    assert(UpgradeProductFromName(L"Microsoft Windows") == UpgradeProductUnknown);
    assert(UpgradeProductFromName(L"ReactOS") == UpgradeProductUnknown);
    assert(UpgradeProductFromName(L"Fake LiberNT Operating System") == UpgradeProductUnknown);
    assert(UpgradeProductFromName(NULL) == UpgradeProductUnknown);
    assert(CanUpgradeBuild(UpgradeProductLiberNT, 1000, 100));
    assert(CanUpgradeBuild(UpgradeProductOS8, 100, 101));
    assert(!CanUpgradeBuild(UpgradeProductOS8, 100, 100));
    assert(!CanUpgradeBuild(UpgradeProductOS8, 100, 99));
    assert(!CanUpgradeBuild(UpgradeProductOS8, 100, 0));
    assert(CanUpgradeBuild(UpgradeProductOS8, 0, 100));
    assert(!CanUpgradeBuild(UpgradeProductUnknown, 1, 100));
    CheckStage(None, FirmwareTypeUefi, 0);
    CheckStage(None, FirmwareTypeBios, 0);
    CheckStage(Existing, FirmwareTypeUefi, ERROR_ALREADY_EXISTS);
    CheckStage(Copy, FirmwareTypeUefi, ERROR_CRC);
    CheckStage(Inventory, FirmwareTypeUefi, ERROR_INVALID_DATA);
    CheckStage(Machine, FirmwareTypeBios, ERROR_BAD_EXE_FORMAT);
    CheckStage(Completion, FirmwareTypeUefi, ERROR_ACCESS_DENIED);
    CheckStage(Add, FirmwareTypeUefi, ERROR_ACCESS_DENIED);
    CheckStage(Record, FirmwareTypeBios, ERROR_ACCESS_DENIED);
    CheckStage(Rollback, FirmwareTypeUefi, ERROR_ACCESS_DENIED);
    puts("Media upgrade policy and 10 staging scenarios passed");
    return 0;
}
