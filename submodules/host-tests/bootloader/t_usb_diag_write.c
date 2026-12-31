/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify USB diagnostics never overwrite files and always attempt cleanup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID, *EFI_HANDLE;
typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG, EFI_STATUS;
typedef size_t UINTN;
typedef uint16_t WCHAR;
typedef int TIME_FIELDS;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#define EFI_SUCCESS 0
#define EFI_NOT_FOUND 1
#define EFI_DEVICE_ERROR 2
#define EFI_ERROR(s) ((s) != EFI_SUCCESS)
#define EFI_FILE_MODE_READ 1
#define EFI_FILE_MODE_WRITE 2
#define EFI_FILE_MODE_CREATE (1ULL << 63)

typedef struct File EFI_FILE_PROTOCOL;
struct File
{
    EFI_STATUS (*Open)(EFI_FILE_PROTOCOL*, EFI_FILE_PROTOCOL**, WCHAR*, uint64_t, uint64_t);
    EFI_STATUS (*Close)(EFI_FILE_PROTOCOL*);
    EFI_STATUS (*Write)(EFI_FILE_PROTOCOL*, UINTN*, VOID*);
    EFI_STATUS (*Read)(EFI_FILE_PROTOCOL*, UINTN*, VOID*);
    EFI_STATUS (*Flush)(EFI_FILE_PROTOCOL*);
    EFI_STATUS (*SetPosition)(EFI_FILE_PROTOCOL*, uint64_t);
    EFI_STATUS (*Delete)(EFI_FILE_PROTOCOL*);
};
typedef struct Filesystem EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;
struct Filesystem { EFI_STATUS (*OpenVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL*, EFI_FILE_PROTOCOL**); };
typedef struct { EFI_STATUS (*HandleProtocol)(EFI_HANDLE, VOID*, VOID**); } EFI_BOOT_SERVICES;
typedef struct { EFI_BOOT_SERVICES* BootServices; } EFI_SYSTEM_TABLE;

static BOOLEAN Usb, Writable, Exists, CheckFails, CreateFails, WriteFails, FlushFails, Corrupt, DeleteFails;
static ULONG Creates, Writes, Reads, Deletes, Closes, Result, CleanupWarning;
static ULONG Position;
static UCHAR Contents[4 * 1024 * 1024];
static EFI_FILE_PROTOCOL Root, File;
static int FwFileSystemGuid;

static EFI_STATUS
Open(EFI_FILE_PROTOCOL* This, EFI_FILE_PROTOCOL** Opened, WCHAR* Path, uint64_t Mode, uint64_t Attr)
{
    assert(This == &Root && Path[0] == '\\' && Attr == 0);
    if (Mode == EFI_FILE_MODE_READ)
    {
        if (CheckFails)
            return EFI_DEVICE_ERROR;
        if (!Exists)
            return EFI_NOT_FOUND;
        *Opened = &File;
        return EFI_SUCCESS;
    }
    assert(Mode == (EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE) && !Exists);
    ++Creates;
    if (CreateFails)
        return EFI_DEVICE_ERROR;
    Exists = TRUE;
    Position = 0;
    *Opened = &File;
    return EFI_SUCCESS;
}

static EFI_STATUS Close(EFI_FILE_PROTOCOL* This) { assert(This == &Root || This == &File); ++Closes; return EFI_SUCCESS; }
static EFI_STATUS Write(EFI_FILE_PROTOCOL* This, UINTN* Size, VOID* Buffer)
{
    assert(This == &File && Position + *Size <= sizeof(Contents));
    ++Writes;
    if (WriteFails)
        return EFI_DEVICE_ERROR;
    memcpy(Contents + Position, Buffer, *Size);
    Position += *Size;
    return EFI_SUCCESS;
}
static EFI_STATUS Read(EFI_FILE_PROTOCOL* This, UINTN* Size, VOID* Buffer)
{
    assert(This == &File && Position + *Size <= sizeof(Contents));
    ++Reads;
    memcpy(Buffer, Contents + Position, *Size);
    if (Corrupt)
        ((PUCHAR)Buffer)[0] ^= 0xFF;
    Position += *Size;
    return EFI_SUCCESS;
}
static EFI_STATUS Flush(EFI_FILE_PROTOCOL* This) { assert(This == &File); return FlushFails ? EFI_DEVICE_ERROR : EFI_SUCCESS; }
static EFI_STATUS SetPosition(EFI_FILE_PROTOCOL* This, uint64_t New)
{
    assert(This == &File && New == 0);
    Position = 0;
    return EFI_SUCCESS;
}
static EFI_STATUS Delete(EFI_FILE_PROTOCOL* This)
{
    assert(This == &File && Exists);
    ++Deletes;
    if (!DeleteFails)
        Exists = FALSE;
    return DeleteFails ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_FILE_PROTOCOL Root = {.Open = Open, .Close = Close};
static EFI_FILE_PROTOCOL File = {.Close = Close, .Write = Write, .Read = Read, .Flush = Flush, .SetPosition = SetPosition, .Delete = Delete};
static EFI_STATUS OpenVolume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* This, EFI_FILE_PROTOCOL** Opened)
{
    (void)This;
    *Opened = &Root;
    return EFI_SUCCESS;
}
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL Fs = {.OpenVolume = OpenVolume};
static EFI_STATUS HandleProtocol(EFI_HANDLE Handle, VOID* Guid, VOID** Protocol)
{
    assert(Handle && Guid == &FwFileSystemGuid);
    *Protocol = &Fs;
    return EFI_SUCCESS;
}
static EFI_BOOT_SERVICES Services = {.HandleProtocol = HandleProtocol};
static EFI_SYSTEM_TABLE Table = {.BootServices = &Services};
static EFI_SYSTEM_TABLE* GlobalSystemTable = &Table;

static EFI_HANDLE FwGetBootDeviceHandle(VOID) { return &Table; }
static BOOLEAN FwIsUsbVolume(EFI_HANDLE Handle) { assert(Handle == &Table); return Usb; }
static BOOLEAN FwBootVolumeIsWritable(EFI_HANDLE Handle) { assert(Handle == &Table); return Writable; }
static PVOID FwAllocatePages(size_t Size) { return malloc(Size); }
static VOID FwFreePages(PVOID Buffer, size_t Size) { (void)Size; free(Buffer); }
static BOOLEAN FwGetTime(TIME_FIELDS* Time) { *Time = 0; return TRUE; }
static BOOLEAN RtlTimeFieldsToTime(TIME_FIELDS* Time, LARGE_INTEGER* Value) { (void)Time; Value->QuadPart = 0; return TRUE; }
static VOID FwPrint(const WCHAR* Format, ...)
{
    if (Format[0] == 'P' && Format[1] == 'A' && Format[2] == 'S' && Format[3] == 'S') Result = 1;
    if (Format[0] == 'F' && Format[1] == 'A' && Format[2] == 'I' && Format[3] == 'L') Result = 2;
    if (Format[0] == 'W' && Format[1] == 'A' && Format[2] == 'R' && Format[3] == 'N') CleanupWarning = 1;
}

#include "usb_diag_write.inc"

static VOID Reset(VOID)
{
    Usb = Writable = TRUE;
    Exists = CheckFails = CreateFails = WriteFails = FlushFails = Corrupt = DeleteFails = FALSE;
    Creates = Writes = Reads = Deletes = Closes = Result = CleanupWarning = Position = 0;
}

int main(void)
{
    Reset(); Usb = FALSE; FwTestBootVolumeWrite(); assert(!Creates && !Writes && !Deletes);
    Reset(); Writable = FALSE; FwTestBootVolumeWrite(); assert(!Creates && !Writes && !Deletes);
    Reset(); Exists = TRUE; FwTestBootVolumeWrite(); assert(Exists && !Creates && !Writes && !Deletes);
    Reset(); CheckFails = TRUE; FwTestBootVolumeWrite(); assert(!Creates && !Writes && !Deletes);
    Reset(); CreateFails = TRUE; FwTestBootVolumeWrite(); assert(Creates == 1 && !Writes && !Deletes);
    Reset(); WriteFails = TRUE; FwTestBootVolumeWrite(); assert(Result == 2 && Deletes == 1 && !Exists);
    Reset(); FlushFails = TRUE; FwTestBootVolumeWrite(); assert(Result == 2 && Deletes == 1 && !Exists);
    Reset(); Corrupt = TRUE; FwTestBootVolumeWrite(); assert(Result == 2 && Deletes == 1 && !Exists);
    Reset(); DeleteFails = TRUE; FwTestBootVolumeWrite(); assert(Result == 1 && Deletes == 1 && Exists && CleanupWarning);
    Reset(); FwTestBootVolumeWrite(); assert(Result == 1 && Writes == 4 && Reads == 4 && Deletes == 1 && !Exists);
    puts("10 USB temporary-file safety cases passed");
    return 0;
}
