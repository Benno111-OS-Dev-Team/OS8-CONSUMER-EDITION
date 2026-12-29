/*
 * PROJECT:     LiberNT virtual display miniports
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     VirtIO 1.2 GPU control queue wire format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#define VG_GET_DISPLAY_INFO 0x0100
#define VG_CREATE_2D        0x0101
#define VG_SET_SCANOUT      0x0103
#define VG_FLUSH            0x0104
#define VG_TRANSFER         0x0105
#define VG_ATTACH           0x0106
#define VG_OK               0x1100
#define VG_OK_DISPLAY_INFO  0x1101
#define VG_FENCE            1
#define VG_FORMAT_BGRX      2
#define VG_RESOURCE         1
#define VG_QUEUE_SIZE       8
#define VG_DESC_NEXT        1
#define VG_DESC_WRITE       2

typedef struct _VG_HEADER
{
    ULONG Type, Flags;
    ULONGLONG Fence;
    ULONG Context;
    ULONG Padding;
} VG_HEADER;

typedef struct _VG_RECT
{
    ULONG X, Y, Width, Height;
} VG_RECT;

typedef struct _VG_DISPLAY
{
    VG_RECT Rect;
    ULONG Enabled, Flags;
} VG_DISPLAY;

typedef struct _VG_DISPLAY_INFO
{
    VG_HEADER Header;
    VG_DISPLAY Displays[16];
} VG_DISPLAY_INFO;

typedef struct _VG_CREATE
{
    VG_HEADER Header;
    ULONG Resource, Format, Width, Height;
} VG_CREATE;

typedef struct _VG_ATTACH_BACKING
{
    VG_HEADER Header;
    ULONG Resource, Count;
    ULONGLONG Address;
    ULONG Length, Padding;
} VG_ATTACH_BACKING;

typedef struct _VG_SCANOUT
{
    VG_HEADER Header;
    VG_RECT Rect;
    ULONG Scanout, Resource;
} VG_SCANOUT;

typedef struct _VG_TRANSFER_REQUEST
{
    VG_HEADER Header;
    VG_RECT Rect;
    ULONGLONG Offset;
    ULONG Resource, Padding;
} VG_TRANSFER_REQUEST;

typedef struct _VG_FLUSH_REQUEST
{
    VG_HEADER Header;
    VG_RECT Rect;
    ULONG Resource, Padding;
} VG_FLUSH_REQUEST;

typedef struct _VG_DESCRIPTOR
{
    ULONGLONG Address;
    ULONG Length;
    USHORT Flags, Next;
} VG_DESCRIPTOR;

typedef struct _VG_AVAIL
{
    volatile USHORT Flags, Index;
    USHORT Ring[VG_QUEUE_SIZE];
} VG_AVAIL;

typedef struct _VG_USED_ELEMENT
{
    ULONG Id, Length;
} VG_USED_ELEMENT;

typedef struct _VG_USED
{
    volatile USHORT Flags, Index;
    volatile VG_USED_ELEMENT Ring[VG_QUEUE_SIZE];
} VG_USED;

static inline BOOLEAN
VgCapabilityRange(ULONG BarLength, ULONG Offset, ULONG Length, ULONG Minimum)
{
    return Length >= Minimum && Offset <= BarLength && Length <= BarLength - Offset;
}

static inline BOOLEAN
VgNotifyRange(ULONG Length, ULONG Multiplier, USHORT Offset, PULONG ByteOffset)
{
    ULONGLONG Value = (ULONGLONG)Multiplier * Offset;
    if (Value > Length || Length - Value < sizeof(USHORT) || (Value & 1))
        return FALSE;
    *ByteOffset = (ULONG)Value;
    return TRUE;
}

static inline BOOLEAN
VgDisplaySize(ULONG Width, ULONG Height, PULONG Bytes)
{
    if (Width < 640 || Height < 480 || Width > 1920 || Height > 1200)
        return FALSE;
    *Bytes = Width * Height * 4;
    return TRUE;
}
