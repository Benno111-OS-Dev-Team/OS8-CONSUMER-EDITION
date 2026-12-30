/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NTFS free cluster search and extent selection regression tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <new>
#include <vector>

using ULONG = uint32_t;
using PUCHAR = uint8_t *;
using UCHAR = uint8_t;
using PULONG = ULONG *;
using ULONGLONG = uint64_t;
using PULONGLONG = ULONGLONG *;
using NTSTATUS = int32_t;
using BOOLEAN = uint8_t;
#define _In_
#define _Inout_
#define _Out_
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND (-1)
#define STATUS_INSUFFICIENT_RESOURCES (-2)
#define STATUS_BUFFER_TOO_SMALL (-3)
#define FALSE 0
#define BITMAP_CHUNK_SIZE 4096
#define PagedPool 0
#define TAG_DATA_RUN 1
using std::min;

struct RTL_BITMAP { ULONG SizeOfBitMap, *Buffer; };
using PRTL_BITMAP = RTL_BITMAP *;
#ifdef NTFS_BITMAP_PORTABLE
#include "ntfs_bitmap_portable.inc"
#else
extern "C" void RtlInitializeBitMap(RTL_BITMAP *, PULONG, ULONG);

#endif
struct Volume
{
    std::vector<UCHAR> Data;
    alignas(ULONG) UCHAR Scratch[BITMAP_CHUNK_SIZE];
};
using PVolume = Volume *;
using PFileRecord = void *;
using PAttribute = void *;
struct DataRun
{
    DataRun *NextRun;
    ULONGLONG LCN, Length;
    bool IsSparse;
};
using PDataRun = DataRun *;

void *operator new(size_t Size, int, int) noexcept { return ::operator new(Size, std::nothrow); }
void operator delete(void *Data, int, int) noexcept { ::operator delete(Data); }

static PUCHAR AcquireBitmapWorkBuffer(PVolume Volume) { return Volume->Scratch; }

static NTSTATUS ReadBitmapBytes(PFileRecord File, PAttribute, PUCHAR Buffer, ULONG Length, ULONGLONG Offset)
{
    Volume *Disk = static_cast<Volume *>(File);
    assert(Offset + Length <= Disk->Data.size() && Length <= BITMAP_CHUNK_SIZE);
    memcpy(Buffer, Disk->Data.data() + Offset, Length);
    return STATUS_SUCCESS;
}

#include "ntfs_bitmap_scan.inc"

static bool Free(const Volume &Disk, ULONGLONG Bit)
{
    return !(Disk.Data[Bit / 8] & (1u << (Bit % 8)));
}

static void Test()
{
    Volume Disk;
    Disk.Data.resize(BITMAP_CHUNK_SIZE * 3);
    uint32_t Seed = 1234567;
    for (unsigned Trial = 0; Trial < 300; ++Trial)
    {
        for (auto &Byte : Disk.Data)
        {
            Seed = Seed * 1664525u + 1013904223u;
            Byte = Trial % 3 == 0 ? 0 : Trial % 3 == 1 ? 0xff : Seed >> 24;
        }
        ULONGLONG Start = (Seed % 30000) + 1, End = Disk.Data.size() * 8 - Trial % 8;
        ULONG Want = Trial * 31 + 1;
        if (Trial % 5 == 0)
        {
            Start = BITMAP_CHUNK_SIZE * 8 - 13;
            End = Start + 89;
            Want = 75;
            for (auto Bit = Start; Bit < End; ++Bit) Disk.Data[Bit / 8] &= ~(1u << (Bit % 8));
        }
        ULONGLONG Expected = UINT64_MAX, Streak = 0, Found = UINT64_MAX;
        for (auto Bit = Start; Bit < End; ++Bit)
        {
            Streak = Free(Disk, Bit) ? Streak + 1 : 0;
            if (Streak == Want) { Expected = Bit - Want + 1; break; }
        }
        NTSTATUS Status = FindContiguousFreeClusters(&Disk, &Disk, nullptr, Start, End, Want, &Found);
        assert(Status == (Expected == UINT64_MAX ? STATUS_NOT_FOUND : STATUS_SUCCESS));
        if (NT_SUCCESS(Status)) assert(Found == Expected);

        ULONG Needed = Want, Count = 0, MaxRuns = 19;
        PDataRun Head = nullptr, Tail = nullptr;
        Status = AppendFreeClustersFromRange(&Disk, &Disk, nullptr, Start, End, &Needed, MaxRuns, &Count, &Head, &Tail);
        ULONG Total = 0, ActualCount = 0;
        ULONGLONG Bit = Start;
        for (auto Run = Head; Run; )
        {
            ++ActualCount;
            while (Bit < End && !Free(Disk, Bit)) ++Bit;
            assert(Run->LCN == Bit && Run->Length && !Run->IsSparse);
            for (ULONGLONG i = 0; i < Run->Length; ++i) assert(Bit < End && Free(Disk, Bit++));
            Total += Run->Length;
            if (Run->NextRun) assert(Bit < Run->NextRun->LCN);
            auto Next = Run->NextRun;
            delete Run;
            Run = Next;
        }
        assert(Count == ActualCount && Needed == Want - Total && Count <= MaxRuns);
        if (Status == STATUS_BUFFER_TOO_SMALL) assert(Count == MaxRuns && Needed > 0);
        else
        {
            assert(Status == STATUS_SUCCESS);
            if (Needed) for (; Bit < End; ++Bit) assert(!Free(Disk, Bit));
        }
    }
    for (unsigned Trial = 0; Trial < 6000; ++Trial)
    {
        ULONG Words[3];
        for (auto &Word : Words)
        {
            Seed = Seed * 1664525u + 1013904223u;
            Word = Seed;
        }
        if (Trial % 5 == 0) Words[1] = 0;
        RTL_BITMAP Bitmap = {83, Words};
        for (ULONG Want = 1; Want <= 83; ++Want)
        {
            ULONG From = Trial % 31, Streak = 0, Current = 0;
            ULONGLONG Actual = UINT64_MAX, Expected = UINT64_MAX;
            for (ULONG Bit = From; Bit < Bitmap.SizeOfBitMap; ++Bit)
            {
                Current = (Words[Bit / 32] & (1u << (Bit % 32))) ? 0 : Current + 1;
                if (Current == Want) { Expected = Bit - Want + 1; break; }
            }
            bool Found = NtfsFindContiguousBitmapRun(&Bitmap, From, 0, Want, &Streak, &Actual);
            assert(Found == (Expected != UINT64_MAX));
            if (Found) assert(Expected == Actual);
        }
    }
    puts("NTFS contiguous and fragmented allocation checks passed");
}

static void Benchmark()
{
    Volume Disk;
    Disk.Data.resize(1 << 20, 0xff);
    std::fill(Disk.Data.end() - 300, Disk.Data.end(), 0);
    volatile ULONGLONG Sum = 0;
    clock_t Start = clock();
    for (unsigned i = 0; i < 30; ++i)
    {
        ULONGLONG Lcn;
        assert(FindContiguousFreeClusters(&Disk, &Disk, nullptr, i, Disk.Data.size() * 8, 2000, &Lcn) == STATUS_SUCCESS);
        Sum += Lcn;
    }
    printf("NTFS contiguous search %.6f s checksum %llu\n", (double)(clock() - Start) / CLOCKS_PER_SEC, (unsigned long long)Sum);
    std::fill(Disk.Data.begin(), Disk.Data.end(), 0);
    Start = clock();
    for (unsigned i = 0; i < 30; ++i)
    {
        ULONG Needed = 8000000, Count = 0;
        PDataRun Head = nullptr, Tail = nullptr;
        assert(AppendFreeClustersFromRange(&Disk, &Disk, nullptr, i, Disk.Data.size() * 8, &Needed, 8, &Count, &Head, &Tail) == STATUS_SUCCESS);
        assert(Needed == 0 && Count == 1);
        Sum += Head->Length;
        delete Head;
    }
    printf("NTFS free extent assembly %.6f s checksum %llu\n", (double)(clock() - Start) / CLOCKS_PER_SEC, (unsigned long long)Sum);
}

static void BenchmarkEdges()
{
    Volume Disk;
    Disk.Data.resize(1 << 20, 0);
    volatile ULONGLONG Sum = 0;
    clock_t Start = clock();
    for (unsigned i = 0; i < 200000; ++i)
    {
        ULONGLONG Lcn;
        assert(FindContiguousFreeClusters(&Disk, &Disk, nullptr, i % 16, Disk.Data.size() * 8, 1, &Lcn) == STATUS_SUCCESS);
        Sum += Lcn;
    }
    printf("NTFS one-cluster allocation %.6f s checksum %llu\n", (double)(clock() - Start) / CLOCKS_PER_SEC, (unsigned long long)Sum);
    std::fill(Disk.Data.begin(), Disk.Data.end(), 0xaa);
    Start = clock();
    for (unsigned i = 0; i < 5; ++i)
    {
        ULONGLONG Lcn;
        assert(FindContiguousFreeClusters(&Disk, &Disk, nullptr, i, Disk.Data.size() * 8, 2, &Lcn) == STATUS_NOT_FOUND);
    }
    printf("NTFS alternating bitmap scan %.6f s\n", (double)(clock() - Start) / CLOCKS_PER_SEC);
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc > 1) { Benchmark(); BenchmarkEdges(); } else Test();
}
