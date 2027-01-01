/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Minimal host types for virtual device protocol tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
typedef uint8_t UCHAR, *PUCHAR;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG;
typedef int32_t LONG, NTSTATUS;
typedef int BOOLEAN, KEVENT, KMUTEX, DXGK_INTERFACE, *PDXGK_INTERFACE;
typedef size_t SIZE_T;
typedef void VOID, *PVOID;
typedef uintptr_t ULONG_PTR;
typedef struct { int64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct { ULONG Width, Height, Format, ScanoutPitch; PHYSICAL_ADDRESS ScanoutPhysicalAddress; ULONGLONG ScanoutSize; PVOID ScanoutShadow; } SOFTGPU_PLATFORM_CONFIG, *PSOFTGPU_PLATFORM_CONFIG;
#define SOFTGPU_POINTER_MAX_WIDTH 64
#define SOFTGPU_POINTER_MAX_HEIGHT 64
#define SOFTGPU_POINTER_PIXEL_COUNT (64*64)
typedef struct _SOFTGPU_DEVICE {
    PVOID PlatformContext;
    ULONG PointerPixels[SOFTGPU_POINTER_PIXEL_COUNT];
    ULONG PointerWidth, PointerHeight, PointerHotX, PointerHotY, PointerShapeGeneration;
    LONG PointerX, PointerY;
    BOOLEAN PointerShapeValid, PointerVisible;
} SOFTGPU_DEVICE, *PSOFTGPU_DEVICE;
#define MmCached 1
#define Executive 0
#define KernelMode 0
#define KeInitializeMutex(m,l) ((void)(m),(void)(l))
#define KeWaitForSingleObject(m,a,b,c,d) ((void)(m),(void)(a),(void)(b),(void)(c),(void)(d))
#define KeReleaseMutex(m,w) ((void)(m),(void)(w))
#define ReadNoFence(p) (*(p))
#define InterlockedExchange(p,v) ((*(p))=(v))
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_CONFIGURATION_ERROR (-1)
#define STATUS_INSUFFICIENT_RESOURCES (-2)
#define STATUS_IO_TIMEOUT (-3)
#define STATUS_NOT_SUPPORTED (-4)
#define STATUS_DEVICE_PROTOCOL_ERROR (-5)
#define STATUS_DEVICE_NOT_READY (-6)
#define NT_SUCCESS(s) ((s)>=0)
#define PAGE_SIZE 4096
#define MAXLONGLONG INT64_MAX
#define SOFTGPU_MAX_DISPLAY_PITCH 16384
#define D3DDDIFMT_X8R8G8B8 22
#define NonPagedPool 0
#define MmNonCached 0
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() 0
#define ASSERT(a) assert(a)
#define C_ASSERT(a) _Static_assert(a,#a)
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof((a)[0]))
#define CONTAINING_RECORD(p,t,m) ((t*)((char*)(p)-offsetof(t,m)))
#define min(a,b) ((a)<(b)?(a):(b))
#define KeMemoryBarrier() __sync_synchronize()
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define ExAllocatePoolZero(pool,n,tag) calloc(1,n)
#define ExFreePoolWithTag(p,tag) free(p)
#define DPRINT1(...) fprintf(stderr,__VA_ARGS__)
#ifndef MmGetPhysicalAddress
#define MmGetPhysicalAddress(p) ((PHYSICAL_ADDRESS){(intptr_t)(p)})
#endif
#define MmAllocateContiguousMemorySpecifyCache(n,l,h,b,c) host_alloc(n,l,h,b,c)
#define MmFreeContiguousMemorySpecifyCache(p,n,c) host_free(p,n,c)
static inline PVOID host_alloc(ULONG n, PHYSICAL_ADDRESS l, PHYSICAL_ADDRESS h, PHYSICAL_ADDRESS b, int c)
{ (void)l;(void)h;(void)b;(void)c;return calloc(1,n); }
static inline VOID host_free(PVOID p, ULONG n, int c) { (void)n;(void)c;free(p); }
static inline PVOID MmMapIoSpace(PHYSICAL_ADDRESS p, ULONG n, int c)
{ (void)n;(void)c;return (PVOID)(intptr_t)p.QuadPart; }
static inline VOID MmUnmapIoSpace(PVOID p, ULONG n) { (void)p;(void)n; }
UCHAR READ_REGISTER_UCHAR(PUCHAR p);
USHORT READ_REGISTER_USHORT(PUSHORT p);
ULONG READ_REGISTER_ULONG(PULONG p);
VOID WRITE_REGISTER_UCHAR(PUCHAR p,UCHAR v);
VOID WRITE_REGISTER_USHORT(PUSHORT p,USHORT v);
VOID WRITE_REGISTER_ULONG(PULONG p,ULONG v);
ULONG READ_PORT_ULONG(PULONG p);
VOID WRITE_PORT_ULONG(PULONG p,ULONG v);
