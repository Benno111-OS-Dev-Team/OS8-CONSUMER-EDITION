/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dirty-page selection and contiguous writeback run tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef uint64_t ULONG64;
typedef uint32_t ULONG;
#define CC_POPCOUNT64(x) ((ULONG)__builtin_popcountll(x))

#ifdef CC_DIRTY_BASELINE
static inline ULONG64 CcDirtyLimitBits(ULONG64 Bits, ULONG MaximumPages, ULONG *Count)
{
    while (CC_POPCOUNT64(Bits) > MaximumPages)
        Bits &= Bits - 1;
    *Count = CC_POPCOUNT64(Bits);
    return Bits;
}
static inline void CcDirtyNextRun(ULONG64 Bits, ULONG *First, ULONG *End)
{
    ULONG Page = 0;
    while ((Bits >> Page & 1) == 0) ++Page;
    *First = Page;
    while (Page < 64 && (Bits >> Page & 1)) ++Page;
    *End = Page;
}
#else
#include "ntos/cc/include/ccdirtybits.h"
#endif

static ULONG64 Random(ULONG64 Value)
{
    Value ^= Value << 13;
    Value ^= Value >> 7;
    return Value ^ (Value << 17);
}

static ULONG64 Mask(ULONG First, ULONG End)
{
    return (End == 64 ? UINT64_MAX : ((UINT64_C(1) << End) - 1)) & (UINT64_MAX << First);
}

static void Test(void)
{
    ULONG64 Bits = 0x1123456789abcdef;
    for (unsigned i = 0; i < 10000; ++i)
    {
        Bits = Random(Bits);
        for (ULONG Limit = 0; Limit <= 65; ++Limit)
        {
            ULONG Count = CC_POPCOUNT64(Bits);
            ULONG64 Expected = Bits;
            while (CC_POPCOUNT64(Expected) > Limit) Expected &= Expected - 1;
            assert(CcDirtyLimitBits(Bits, Limit, &Count) == Expected);
            assert(Count == CC_POPCOUNT64(Expected));
        }
        ULONG64 Left = Bits;
        while (Left)
        {
            ULONG First, End, ExpectedFirst = 0, ExpectedEnd;
            while (!(Left & (UINT64_C(1) << ExpectedFirst))) ++ExpectedFirst;
            ExpectedEnd = ExpectedFirst;
            while (ExpectedEnd < 64 && (Left & (UINT64_C(1) << ExpectedEnd))) ++ExpectedEnd;
            CcDirtyNextRun(Left, &First, &End);
            assert(First == ExpectedFirst && End == ExpectedEnd);
            Left &= ~Mask(First, End);
        }
    }
    ULONG Count = 64, First, End;
    assert(CcDirtyLimitBits(UINT64_MAX, 0, &Count) == 0 && Count == 0);
    CcDirtyNextRun(UINT64_MAX, &First, &End);
    assert(First == 0 && End == 64);
    CcDirtyNextRun(UINT64_C(1) << 63, &First, &End);
    assert(First == 63 && End == 64);
    puts("Cache dirty-page selection and run checks passed");
}

static void Benchmark(void)
{
    ULONG64 Bits = 0xbf458973456abcdeULL, Sum = 0;
    clock_t Start = clock();
    for (unsigned i = 0; i < 2000000; ++i)
    {
        Bits = Random(Bits);
        ULONG Count = CC_POPCOUNT64(Bits);
        Sum += CcDirtyLimitBits(Bits, i & 15, &Count) + Count;
    }
    printf("limit %.6f s checksum %llu\n", (double)(clock() - Start) / CLOCKS_PER_SEC, (unsigned long long)Sum);
    Bits = 0xbf458973456abcdeULL;
    Start = clock();
    for (unsigned i = 0; i < 2000000; ++i)
    {
        Bits = Random(Bits);
        ULONG First, End;
        ULONG64 Sparse = (UINT64_C(1) << (Bits & 63));
        CcDirtyNextRun(Sparse, &First, &End);
        Sum += First + End;
    }
    printf("run %.6f s checksum %llu\n", (double)(clock() - Start) / CLOCKS_PER_SEC, (unsigned long long)Sum);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--benchmark")) Benchmark(); else Test();
    return 0;
}
