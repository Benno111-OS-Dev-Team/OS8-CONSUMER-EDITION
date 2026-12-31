/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     First boot completion gate and automatic sign-in credential handling
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef uint32_t DWORD;
typedef int BOOL, NTSTATUS, HKEY, LSA_HANDLE;
typedef unsigned char BYTE;
typedef wchar_t WCHAR;
typedef const WCHAR *PCWSTR;
typedef struct { DWORD Length; } LSA_OBJECT_ATTRIBUTES;
typedef struct { PCWSTR Buffer; } LSA_UNICODE_STRING;
typedef struct
{
    BOOL SingleUser;
    WCHAR UserName[64], Password[64], ComputerName[64];
} SETUPDATA, *PSETUPDATA;

#define VOID void
#define TRUE 1
#define FALSE 0
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_ACCESS_DENIED 5
#define HKEY_LOCAL_MACHINE 1
#define KEY_SET_VALUE 2
#define REG_SZ 1
#define REG_DWORD 4
#define POLICY_CREATE_SECRET 1
#define POLICY_GET_PRIVATE_INFORMATION 2
#define STATUS_SUCCESS 0
#define STATUS_OBJECT_NAME_NOT_FOUND (-1)
#define NT_SUCCESS(a) ((a) >= 0)

static unsigned Checks, Failures;
#define CHECK(e) do { ++Checks; if (!(e)) { ++Failures; printf("failure at line %d: %s\n", __LINE__, #e); } } while (0)
static BOOL AutoLogon, PasswordInRegistry, Secret, Pending, ConfigPending, CommandPresent;
static DWORD Oobe, SystemSetup, SetupType;
static PCWSTR FailValue;
static BOOL FailSecret;

static DWORD RegOpenKeyExW(HKEY Root, PCWSTR Path, DWORD Options, DWORD Access, HKEY *Key)
{
    *Key = !wcscmp(Path, L"SYSTEM\\Setup") ? 1 : 2;
    return ERROR_SUCCESS;
}
static DWORD RegSetValueExW(HKEY Key, PCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Value, DWORD Size)
{
    if (FailValue && !wcscmp(FailValue, Name))
        return ERROR_ACCESS_DENIED;
    if (!wcscmp(Name, L"AutoAdminLogon"))
        AutoLogon = !wcscmp((PCWSTR)Value, L"1");
    else if (!wcscmp(Name, L"DefaultPassword"))
    {
        CHECK(!*(PCWSTR)Value); /* no nonempty password may be placed in the registry */
        PasswordInRegistry = TRUE;
    }
    else if (!wcscmp(Name, L"OOBEInProgress"))
        memcpy(&Oobe, Value, sizeof(Oobe));
    else if (!wcscmp(Name, L"SystemSetupInProgress"))
        memcpy(&SystemSetup, Value, sizeof(SystemSetup));
    else if (!wcscmp(Name, L"SetupType"))
    {
        CHECK(!Oobe && !SystemSetup && Pending);
        memcpy(&SetupType, Value, sizeof(SetupType));
    }
    return ERROR_SUCCESS;
}
static DWORD RegDeleteValueW(HKEY Key, PCWSTR Name)
{
    if (!wcscmp(Name, L"DefaultPassword"))
        PasswordInRegistry = FALSE;
    else if (!wcscmp(Name, L"OsFirstBootPending"))
        Pending = FALSE;
    else if (!wcscmp(Name, L"OsFirstBootConfigPending"))
        ConfigPending = FALSE;
    else if (!wcscmp(Name, L"CmdLine"))
        CommandPresent = FALSE;
    return ERROR_SUCCESS;
}
static DWORD RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
static DWORD RegFlushKey(HKEY Key) { return ERROR_SUCCESS; }
static NTSTATUS LsaOpenPolicy(void *System, LSA_OBJECT_ATTRIBUTES *Attributes, DWORD Access, LSA_HANDLE *Policy)
{
    *Policy = 1;
    return STATUS_SUCCESS;
}
static void RtlInitUnicodeString(LSA_UNICODE_STRING *String, PCWSTR Text) { String->Buffer = Text; }
static NTSTATUS LsaStorePrivateData(LSA_HANDLE Policy, LSA_UNICODE_STRING *Name, LSA_UNICODE_STRING *Password)
{
    CHECK(!wcscmp(Name->Buffer, L"DefaultPassword"));
    if (FailSecret)
        return -2;
    Secret = Password != NULL;
    return STATUS_SUCCESS;
}
static NTSTATUS LsaClose(LSA_HANDLE Policy) { return STATUS_SUCCESS; }
static DWORD LsaNtStatusToWinError(NTSTATUS Status) { return Status ? ERROR_ACCESS_DENIED : ERROR_SUCCESS; }

#include "firstboot_gate.h"

static void ResetGate(void)
{
    Pending = ConfigPending = CommandPresent = TRUE;
    Oobe = SystemSetup = SetupType = 1;
    FailValue = NULL;
}

int main(void)
{
    SETUPDATA Data = {0};
    const PCWSTR GateValues[] = {L"OOBEInProgress", L"SystemSetupInProgress", L"SetupType"};
    unsigned Index;

    wcscpy(Data.UserName, L"Owner");
    wcscpy(Data.Password, L"test only credential");
    AutoLogon = PasswordInRegistry = Secret = TRUE;
    CHECK(!WriteFirstBootLogonSettings(&Data, L"LOCAL"));
    CHECK(!AutoLogon && !PasswordInRegistry && !Secret);

    Data.SingleUser = TRUE;
    CHECK(!WriteFirstBootLogonSettings(&Data, L"LOCAL"));
    CHECK(AutoLogon && !PasswordInRegistry && Secret);
    FailSecret = TRUE;
    CHECK(WriteFirstBootLogonSettings(&Data, L"LOCAL") == ERROR_ACCESS_DENIED);
    CHECK(!AutoLogon && !PasswordInRegistry);
    FailSecret = FALSE;
    Data.Password[0] = 0;
    CHECK(!WriteFirstBootLogonSettings(&Data, L"LOCAL"));
    CHECK(AutoLogon && PasswordInRegistry && !Secret);

    for (Index = 0; Index < sizeof(GateValues) / sizeof(GateValues[0]); ++Index)
    {
        ResetGate();
        FailValue = GateValues[Index];
        CHECK(EndInteractiveFirstBoot() != ERROR_SUCCESS);
        CHECK(SetupType == 1 && Pending && ConfigPending && CommandPresent);
    }
    ResetGate();
    CHECK(EndInteractiveFirstBoot() == ERROR_SUCCESS);
    CHECK(!SetupType && !Oobe && !SystemSetup && !Pending && !ConfigPending && !CommandPresent);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
