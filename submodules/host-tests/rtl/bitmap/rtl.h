/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Portable type shim for the RTL bitmap implementation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef uint8_t UCHAR, BOOLEAN, *PUCHAR;
typedef int8_t CCHAR;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONG64, ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef void VOID;
typedef struct { ULONG SizeOfBitMap; ULONG *Buffer; } RTL_BITMAP, *PRTL_BITMAP;
typedef struct { ULONG64 SizeOfBitMap; ULONG64 *Buffer; } RTL_BITMAP64, *PRTL_BITMAP64;
typedef struct { ULONG StartingIndex, NumberOfBits; } RTL_BITMAP_RUN, *PRTL_BITMAP_RUN;
typedef struct { ULONG64 StartingIndex, NumberOfBits; } RTL_BITMAP_RUN64, *PRTL_BITMAP_RUN64;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define IN
#define _In_
#define _Out_
#define _In_opt_
#define _Inout_
#define _Out_opt_
#define _In_range_(...)
#define __drv_aliasesMem
#define min(a,b) ((a)<(b)?(a):(b))
#define RtlMoveMemory memmove
#define RtlCopyMemory memcpy
#define BitScanForward(Index, Mask) ((Mask) ? (*(Index) = __builtin_ctz((uint32_t)(Mask)), TRUE) : FALSE)
#define BitScanReverse(Index, Mask) ((Mask) ? (*(Index) = 31 - __builtin_clz((uint32_t)(Mask)), TRUE) : FALSE)
#define BitScanForward64(Index, Mask) ((Mask) ? (*(Index) = __builtin_ctzll((uint64_t)(Mask)), TRUE) : FALSE)
#define BitScanReverse64(Index, Mask) ((Mask) ? (*(Index) = 63 - __builtin_clzll((uint64_t)(Mask)), TRUE) : FALSE)
static inline void RtlFillMemoryUlong(void *Dst, size_t Bytes, ULONG Value)
{
    ULONG *Word = Dst;
    while (Bytes >= sizeof(*Word)) { *Word++ = Value; Bytes -= sizeof(*Word); }
}
static inline void RtlFillMemoryUlonglong(void *Dst, size_t Bytes, ULONG64 Value)
{
    ULONG64 *Word = Dst;
    while (Bytes >= sizeof(*Word)) { *Word++ = Value; Bytes -= sizeof(*Word); }
}
