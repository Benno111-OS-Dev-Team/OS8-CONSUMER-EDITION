/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bitmap bulk-operation regression tests and optional benchmark
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "sdk/lib/rtl/bitmap.c"

static unsigned State = 0x6abcf89d;
static unsigned Random(void)
{
    State ^= State << 13;
    State ^= State >> 17;
    State ^= State << 5;
    return State;
}

static unsigned Get(const unsigned char *Data, size_t Bit)
{
    return (Data[Bit / 8] >> (Bit % 8)) & 1;
}

static void Set(unsigned char *Data, size_t Bit, unsigned Value)
{
    unsigned char Mask = 1u << (Bit % 8);
    Data[Bit / 8] = (Data[Bit / 8] & ~Mask) | (Value ? Mask : 0);
}

static size_t Count(const unsigned char *Data, size_t Start, size_t Length)
{
    size_t Result = 0;
    for (size_t i = 0; i < Length; ++i) Result += Get(Data, Start + i);
    return Result;
}

static void Test(void)
{
    BITMAP_BUFFER Source[12], Destination[12], Expected[12];
    unsigned char *Src = (unsigned char *)Source, *Dst = (unsigned char *)Destination;
    unsigned char *Ref = (unsigned char *)Expected;
    RTL_BITMAP S, D;
    const size_t Capacity = sizeof(Source) * 8;
    for (unsigned Trial = 0; Trial < 5000; ++Trial)
    {
        for (size_t i = 0; i < sizeof(Source); ++i) { Src[i] = Random(); Dst[i] = Random(); }
        size_t Size = Random() % (Capacity + 1), Other = Random() % (Capacity + 1);
        RtlInitializeBitMap(&S, Source, Size);
        RtlInitializeBitMap(&D, Destination, Other);
        assert(RtlNumberOfSetBits(&S) == Count(Src, 0, Size));
        assert(RtlNumberOfClearBits(&S) == Size - Count(Src, 0, Size));
        if (Size)
        {
            size_t Start = Random() % Size, Length = 1 + Random() % (Size - Start);
            assert(RtlNumberOfSetBitsInRange(&S, Start, Length) == Count(Src, Start, Length));
        }
        assert(RtlNumberOfSetBitsInRange(&S, Size, 1) == MAXINDEX);
        assert(RtlNumberOfSetBitsInRange(&S, 0, 0) == MAXINDEX);

        size_t Offset = Other ? Random() % Other : 0;
        if (Trial % 2 == 0) Offset &= ~(size_t)7;
        size_t Length = min(Size, Other - Offset);
        memcpy(Expected, Destination, sizeof(Expected));
        for (size_t i = 0; i < Length; ++i) Set(Ref, Offset + i, Get(Src, i));
        RtlCopyBitMap(&S, &D, Offset);
        assert(!memcmp(Dst, Ref, sizeof(Expected)));

        memcpy(Expected, Destination, sizeof(Expected));
        for (size_t i = 0; i < min(Size, Other); ++i) Set(Ref, i, Get(Ref, i) & Get(Src, i));
        RtlIntersectBitMaps(&D, &S);
        assert(!memcmp(Dst, Ref, sizeof(Expected)));

        memcpy(Destination, Source, sizeof(Destination));
        memcpy(Expected, Source, sizeof(Expected));
        RtlInitializeBitMap(&S, Destination, Size);
        RtlInitializeBitMap(&D, Destination, Other);
        for (size_t i = Length; i-- > 0;) Set(Ref, Offset + i, Get(Ref, i));
        RtlCopyBitMap(&S, &D, Offset);
        assert(!memcmp(Dst, Ref, sizeof(Expected)));
    }
    for (unsigned Trial = 0; Trial < 200; ++Trial)
    {
        for (size_t i = 0; i < sizeof(Destination); ++i) Dst[i] = Random();
        memcpy(Expected, Destination, sizeof(Expected));
        size_t Size = (sizeof(Destination) - sizeof(BITMAP_BUFFER)) * 8 - (Trial & 7);
        RtlInitializeBitMap(&S, Destination, Size);
        RtlInitializeBitMap(&D, Destination + 1, Size);
        for (size_t i = Size; i-- > 0;) Set(Ref, sizeof(BITMAP_BUFFER) * 8 + i, Get(Ref, i));
        RtlCopyBitMap(&S, &D, 0);
        assert(!memcmp(Dst, Ref, sizeof(Expected)));

        memcpy(Expected, Destination, sizeof(Expected));
        for (size_t i = 0; i < Size; ++i)
            Set(Ref, sizeof(BITMAP_BUFFER) * 8 + i, Get(Ref, sizeof(BITMAP_BUFFER) * 8 + i) & Get(Ref, i));
        RtlIntersectBitMaps(&D, &S);
        assert(!memcmp(Dst, Ref, sizeof(Expected)));
    }
    puts("Bitmap bulk-operation regression checks passed");
}

static void Benchmark(void)
{
    enum { Bytes = 256 * 1024, Trials = 40 };
    BITMAP_BUFFER *Source = malloc(Bytes), *Destination = malloc(Bytes);
    assert(Source && Destination);
    for (size_t i = 0; i < Bytes; ++i) ((UCHAR *)Source)[i] = Random();
    memset(Destination, 0x5a, Bytes);
    RTL_BITMAP S, D;
    RtlInitializeBitMap(&S, Source, Bytes * 8 - 3);
    RtlInitializeBitMap(&D, Destination, Bytes * 8 - 1);
    volatile BITMAP_INDEX Sum = 0;
    clock_t Start = clock();
    for (int i = 0; i < Trials; ++i) Sum += RtlNumberOfSetBits(&S);
    printf("count %.5f ", (double)(clock() - Start) / CLOCKS_PER_SEC);
    Start = clock();
    for (int i = 0; i < Trials; ++i) Sum += RtlNumberOfSetBitsInRange(&S, 5, S.SizeOfBitMap - 5);
    printf("range %.5f ", (double)(clock() - Start) / CLOCKS_PER_SEC);
    Start = clock();
    for (int i = 0; i < Trials; ++i) { RtlCopyBitMap(&S, &D, 0); Sum += D.Buffer[i]; }
    printf("copy %.5f ", (double)(clock() - Start) / CLOCKS_PER_SEC);
    Start = clock();
    for (int i = 0; i < Trials; ++i) { RtlIntersectBitMaps(&D, &S); Sum += D.Buffer[i]; }
    printf("intersect %.5f checksum %llu\n", (double)(clock() - Start) / CLOCKS_PER_SEC, (unsigned long long)Sum);
    free(Source);
    free(Destination);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--benchmark")) Benchmark();
    else Test();
    return 0;
}
