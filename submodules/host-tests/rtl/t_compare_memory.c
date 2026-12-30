/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Prefix comparison alignment, bounds and performance tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef unsigned char UCHAR, *PUCHAR;
typedef void VOID;
#define IN
#define NTAPI
#define RtlCopyMemory memcpy

#include "compare_memory.inc"

static void Test(void)
{
    UCHAR A[160], B[160];
    for (unsigned i = 0; i < sizeof(A); ++i) A[i] = (UCHAR)(i * 43 + 17);
    for (unsigned First = 0; First < sizeof(ULONG_PTR); ++First)
        for (unsigned Second = 0; Second < sizeof(ULONG_PTR); ++Second)
            for (unsigned Length = 0; Length < 140; ++Length)
            {
                memcpy(B + Second, A + First, Length);
                assert(RtlCompareMemory(A + First, B + Second, Length) == Length);
                for (unsigned Mismatch = 0; Mismatch < Length; ++Mismatch)
                {
                    B[Second + Mismatch] ^= 0x80;
                    assert(RtlCompareMemory(A + First, B + Second, Length) == Mismatch);
                    B[Second + Mismatch] ^= 0x80;
                }
            }
    for (size_t Length = 1; Length <= 128; ++Length)
    {
        UCHAR *Left = malloc(Length), *Right = malloc(Length);
        assert(Left && Right);
        memset(Left, 0xa5, Length);
        memset(Right, 0xa5, Length);
        assert(RtlCompareMemory(Left, Right, Length) == Length);
        Right[Length - 1] = 0;
        assert(RtlCompareMemory(Left, Right, Length) == Length - 1);
        free(Left);
        free(Right);
    }
    assert(RtlCompareMemory(NULL, NULL, 0) == 0);
    puts("RTL memory prefix comparison checks passed");
}

static void Benchmark(void)
{
    const size_t Size = 262144;
    UCHAR *A = malloc(Size + 4), *B = malloc(Size + 4);
    assert(A && B);
    for (size_t i = 0; i < Size; ++i) A[i + 1] = (UCHAR)i;
    memcpy(B + 3, A + 1, Size);
    volatile SIZE_T Sum = 0;
    clock_t Start = clock();
    for (unsigned i = 0; i < 1200; ++i) Sum += RtlCompareMemory(A + 1, B + 3, Size);
    printf("equal prefix %.6f s ", (double)(clock() - Start)/CLOCKS_PER_SEC);
    B[Size + 2] ^= 0x80;
    Start = clock();
    for (unsigned i = 0; i < 1200; ++i) Sum += RtlCompareMemory(A + 1, B + 3, Size);
    printf("end mismatch %.6f s checksum %llu\n", (double)(clock() - Start)/CLOCKS_PER_SEC, (unsigned long long)Sum);
    free(A); free(B);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--benchmark")) Benchmark(); else Test();
    return 0;
}
