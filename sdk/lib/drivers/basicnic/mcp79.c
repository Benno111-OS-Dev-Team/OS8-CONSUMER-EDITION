/*
 * PROJECT:     OS polled Ethernet drivers
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     NVIDIA MCP79 Ethernet (including 2009 Intel Macs)
 *
 * Hardware register and descriptor information: FreeBSD sys/dev/nfe/
 * if_nfereg.h and if_nfe.c (ISC), with an independent, single-buffer,
 * polled implementation using the OS basicnic interface.
 *
 * Copyright (c) 2005, 2006 Jonathan Gray <jsg@openbsd.org>
 * Copyright (c) 2006 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2006 Shigeaki Tagashira <shigeaki@se.hiroshima-u.ac.jp>
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#define NOEXTAPI
#include <ntifs.h>
#include <kdnetextensibility.h>
#include "basicnic.h"

#define MCP_IRQ_STATUS    0x000
#define MCP_IRQ_MASK      0x004
#define MCP_SETUP6        0x008
#define MCP_MAC_RESET     0x03c
#define MCP_MISC          0x080
#define MCP_TX_CONTROL    0x084
#define MCP_RX_FILTER     0x08c
#define MCP_RX_BUFSIZE    0x090
#define MCP_RX_CONTROL    0x094
#define MCP_RANDOM_SEED   0x09c
#define MCP_SETUP1        0x0a0
#define MCP_SETUP2        0x0a4
#define MCP_MAC_HIGH      0x0a8
#define MCP_MAC_LOW       0x0ac
#define MCP_MC_HIGH       0x0b0
#define MCP_MC_LOW        0x0b4
#define MCP_MC_MASK_HIGH  0x0b8
#define MCP_MC_MASK_LOW   0x0bc
#define MCP_PHY_INTERFACE 0x0c0
#define MCP_TX_RING_LO    0x100
#define MCP_RX_RING_LO    0x104
#define MCP_RING_SIZE     0x108
#define MCP_TX_CONFIG     0x10c
#define MCP_LINK_SPEED    0x110
#define MCP_DMA_CONTROL   0x144
#define MCP_TX_RING_HI    0x148
#define MCP_RX_RING_HI    0x14c
#define MCP_PHY_STATUS    0x180
#define MCP_SETUP4        0x184
#define MCP_STATUS        0x188
#define MCP_PHY_CONTROL   0x190
#define MCP_PHY_DATA      0x194
#define MCP_WOL_CONTROL   0x200
#define MCP_POWER_STATE   0x26c
#define MCP_VLAN_CONTROL  0x300
#define MCP_POWER2        0x600

#define MCP_DMA_V3        0x2200
#define MCP_DMA_RESET     0x0010
#define MCP_DMA_HOLD      0x0004
#define MCP_DMA_ENABLE    0x0002
#define MCP_DMA_KICK      0x0001
#define MCP_OWN           0x8000
#define MCP_RX_VALID      0x2000
#define MCP_RX_ERROR      0x4000
#define MCP_TX_LAST       0x2000
#define MCP_TX_ERROR      0x5c04
#define MCP_RX_LEN_MASK   0x3fff
#define MCP_PHY_BUSY      0x8000
#define MCP_PHY_WRITE     0x0400
#define MCP_PHY_ERROR     0x0001
#define MCP_DMA_MAX       0xffffffffffULL

#define MCP_COUNT         128
#define MCP_BUFFER        2048
#define MCP_MAX_FRAME     1514
#define MCP_MIN_FRAME     14
#define MCP_TX_PAD        60
#define MCP_RING_BYTES    (2 * MCP_COUNT * sizeof(MCP_DESC))

/* MCP79 uses the 16-byte descriptor (40-bit physical address, high word first). */
typedef struct _MCP_DESC
{
    ULONG AddressHigh;
    ULONG AddressLow;
    ULONG Vlan;
    USHORT Length;
    USHORT Flags;
} MCP_DESC;
C_ASSERT(sizeof(MCP_DESC) == 16);

typedef struct _MCP_ADAPTER
{
    PUCHAR Registers;
    PKDNET_SHARED_DATA Shared;
    volatile MCP_DESC* Rx;
    volatile MCP_DESC* Tx;
    PUCHAR RxBuffer;
    PUCHAR TxBuffer;
    ULONG RxNext;
    ULONG TxNext;
    ULONG LinkPoll;
    ULONG Speed;
    BOOLEAN FullDuplex;
    UCHAR Phy;
    BOOLEAN TxReserved;
    BOOLEAN RxHeld[MCP_COUNT];
    USHORT RxLength[MCP_COUNT];
} MCP_ADAPTER, *PMCP_ADAPTER;

static ULONG
McpRead(PMCP_ADAPTER A, ULONG Register)
{
    return KdNetExtensibilityImports->ReadRegisterULong((PULONG)(A->Registers + Register));
}

static VOID
McpWrite(PMCP_ADAPTER A, ULONG Register, ULONG Value)
{
    KdNetExtensibilityImports->WriteRegisterULong((PULONG)(A->Registers + Register), Value);
}

static VOID
McpDelay(ULONG Us)
{
    KdNetExtensibilityImports->StallExecutionProcessor(Us);
}

static ULONG64
McpPhysical(PVOID Address)
{
    return (ULONG64)KdNetExtensibilityImports->GetPhysicalAddress(Address).QuadPart;
}

static ULONG
McpContextOffset(VOID)
{
    return (sizeof(MCP_ADAPTER) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static ULONG NTAPI
McpContextSize(PDEBUG_DEVICE_DESCRIPTOR Device)
{
    UNREFERENCED_PARAMETER(Device);
    return McpContextOffset() + MCP_RING_BYTES + 2 * MCP_COUNT * MCP_BUFFER;
}

static BOOLEAN
McpDevice(PDEBUG_DEVICE_DESCRIPTOR Device)
{
    return Device->VendorID == 0x10de &&
           Device->DeviceID >= 0x0ab0 && Device->DeviceID <= 0x0ab3 &&
           Device->BaseClass == 2 && Device->SubClass == 0;
}

/* Standard clause-22 MII operations; never wait indefinitely for an absent PHY. */
static BOOLEAN
McpMii(PMCP_ADAPTER A, UCHAR Phy, UCHAR Reg, BOOLEAN Write, PUSHORT Value)
{
    ULONG i;

    McpWrite(A, MCP_PHY_STATUS, 0xf);
    for (i = 0; i < 100; i++)
    {
        if (!(McpRead(A, MCP_PHY_CONTROL) & MCP_PHY_BUSY))
            break;
        McpDelay(10);
    }
    if (i == 100)
        return FALSE;

    if (Write)
        McpWrite(A, MCP_PHY_DATA, *Value);
    McpWrite(A, MCP_PHY_CONTROL, ((ULONG)Phy << 5) | Reg | (Write ? MCP_PHY_WRITE : 0));
    for (i = 0; i < 100; i++)
    {
        McpDelay(10);
        if (!(McpRead(A, MCP_PHY_CONTROL) & MCP_PHY_BUSY))
        {
            if (McpRead(A, MCP_PHY_STATUS) & MCP_PHY_ERROR)
                return FALSE;
            if (!Write)
                *Value = (USHORT)McpRead(A, MCP_PHY_DATA);
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
McpUpdateLink(PMCP_ADAPTER A)
{
    USHORT Status, Control, Local, Peer, GigLocal = 0, GigPeer = 0;
    ULONG Speed = 0, Phy, Seed, Mode, Setup;
    BOOLEAN Full = FALSE;

    /* BMSR is latch-low; read twice to obtain the present link state. */
    if (McpMii(A, A->Phy, 1, FALSE, &Status) &&
        McpMii(A, A->Phy, 1, FALSE, &Status) && Status != 0xffff &&
        (Status & 0x0004) && McpMii(A, A->Phy, 0, FALSE, &Control) && Control != 0xffff)
    {
        if (!(Control & 0x1000))
        {
            Speed = (Control & 0x0040) ? 1000 : ((Control & 0x2000) ? 100 : 10);
            Full = (Control & 0x0100) != 0;
        }
        else if ((Status & 0x0020) &&
                 McpMii(A, A->Phy, 4, FALSE, &Local) &&
                 McpMii(A, A->Phy, 5, FALSE, &Peer) &&
                 Local != 0xffff && Peer != 0xffff)
        {
            if (Status & 0x0100)
            {
                McpMii(A, A->Phy, 9, FALSE, &GigLocal);
                McpMii(A, A->Phy, 10, FALSE, &GigPeer);
            }
            if (GigLocal != 0xffff && GigPeer != 0xffff &&
                (GigLocal & 0x0200) && (GigPeer & 0x0800))
            {
                Speed = 1000;
                Full = TRUE;
            }
            else if ((Local & Peer) & 0x0100)
            {
                Speed = 100;
                Full = TRUE;
            }
            else if ((Local & Peer) & 0x0080)
                Speed = 100;
            else if ((Local & Peer) & 0x0040)
            {
                Speed = 10;
                Full = TRUE;
            }
            else if ((Local & Peer) & 0x0020)
                Speed = 10;
        }
    }

    if (A->Speed != Speed || A->FullDuplex != Full)
    {
        McpWrite(A, MCP_RX_CONTROL, 0);
        McpWrite(A, MCP_TX_CONTROL, 0);
        if (Speed)
        {
            Phy = McpRead(A, MCP_PHY_INTERFACE) & ~0x103UL;
            Seed = McpRead(A, MCP_RANDOM_SEED) & ~0x3ff00UL;
            if (!Full)
                Phy |= 0x100;
            if (Speed == 1000)
            {
                Phy |= 2;
                Seed |= 0x7400;
                Mode = 0x32;
            }
            else if (Speed == 100)
            {
                Phy |= 1;
                Seed |= 0x2d00;
                Mode = 0x64;
            }
            else
            {
                Seed |= 0x7f00;
                Mode = 0x3e8;
            }
            Setup = (Phy & 0x10000000) ? (Speed == 1000 ? 0x14050f : 0x16070f) : 0x15050f;
            McpWrite(A, MCP_SETUP1, Setup);
            McpWrite(A, MCP_RANDOM_SEED, Seed);
            McpWrite(A, MCP_PHY_INTERFACE, Phy);
            McpWrite(A, MCP_MISC, 0x003b0f3c | (Full ? 0 : 2));
            McpWrite(A, MCP_LINK_SPEED, 0x10000 | Mode);
            McpWrite(A, MCP_RX_CONTROL, 1);
            McpWrite(A, MCP_TX_CONTROL, 1);
        }
        A->Speed = Speed;
        A->FullDuplex = Full;
    }
    A->Shared->LinkSpeed = Speed;
    A->Shared->LinkDuplex = Full;
    *A->Shared->LinkState = Speed != 0;
}

static VOID
McpArmRx(PMCP_ADAPTER A, ULONG Index)
{
    ULONG64 Address = McpPhysical(A->RxBuffer + Index * MCP_BUFFER);
    volatile MCP_DESC* D = &A->Rx[Index];

    D->AddressHigh = (ULONG)(Address >> 32);
    D->AddressLow = (ULONG)Address;
    D->Vlan = 0;
    D->Length = MCP_BUFFER;
    A->RxHeld[Index] = FALSE;
    A->RxLength[Index] = 0;
    KeMemoryBarrier();
    D->Flags = MCP_OWN;
}

static BOOLEAN
McpSetMaster(PMCP_ADAPTER A, BOOLEAN Enable)
{
    PDEBUG_DEVICE_DESCRIPTOR Device = A->Shared->Device;
    USHORT Command;
    const ULONG Offset = FIELD_OFFSET(PCI_COMMON_HEADER, Command);

    if (KdNetExtensibilityImports->GetPciDataByOffset(Device->Bus, Device->Slot, &Command,
                                                     Offset, sizeof(Command)) != sizeof(Command) ||
        Command == 0xffff)
        return FALSE;
    Command |= PCI_ENABLE_MEMORY_SPACE;
    if (Enable)
        Command |= PCI_ENABLE_BUS_MASTER;
    else
        Command &= ~PCI_ENABLE_BUS_MASTER;
    if (KdNetExtensibilityImports->SetPciDataByOffset(Device->Bus, Device->Slot, &Command,
                                                     Offset, sizeof(Command)) != sizeof(Command) ||
        KdNetExtensibilityImports->GetPciDataByOffset(Device->Bus, Device->Slot, &Command,
                                                     Offset, sizeof(Command)) != sizeof(Command))
        return FALSE;
    return Command != 0xffff && !!(Command & PCI_ENABLE_BUS_MASTER) == Enable;
}

static VOID NTAPI
McpShutdown(PVOID Context)
{
    PMCP_ADAPTER A = Context;

    McpWrite(A, MCP_IRQ_MASK, 0);
    McpWrite(A, MCP_RX_CONTROL, 0);
    McpWrite(A, MCP_TX_CONTROL, 0);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3 | MCP_DMA_RESET | MCP_DMA_HOLD);
    McpRead(A, MCP_DMA_CONTROL);
    McpDelay(100);
    McpSetMaster(A, FALSE);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3 | MCP_DMA_HOLD);
    McpRead(A, MCP_DMA_CONTROL);
    *A->Shared->LinkState = 0;
}

static NTSTATUS NTAPI
McpInitialize(PKDNET_SHARED_DATA Shared)
{
    PMCP_ADAPTER A = Shared->Hardware;
    PDEBUG_DEVICE_DESCRIPTOR Device = Shared->Device;
    ULONG64 Start, End, Address;
    ULONG i, Low, High, Power;
    USHORT Id1, Id2, Control;
    PUCHAR Mac = Shared->TargetMacAddress;

    if (!McpDevice(Device) || !Device->BaseAddress[0].Valid ||
        Device->BaseAddress[0].Type != CmResourceTypeMemory ||
        Device->BaseAddress[0].Length < MCP_POWER2 + sizeof(ULONG) ||
        !Device->BaseAddress[0].TranslatedAddress)
        return STATUS_NO_SUCH_DEVICE;

    Start = McpPhysical(A);
    End = McpPhysical((PUCHAR)A + McpContextSize(Device) - 1);
    /* The hardware only decodes 40 address bits and the rings must be aligned. */
    if ((Start & 15) || Start > MCP_DMA_MAX || End > MCP_DMA_MAX ||
        End < Start || End - Start != McpContextSize(Device) - 1)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(A, sizeof(*A));
    A->Registers = Device->BaseAddress[0].TranslatedAddress;
    A->Shared = Shared;
    A->Rx = (PVOID)((PUCHAR)A + McpContextOffset());
    A->Tx = A->Rx + MCP_COUNT;
    A->RxBuffer = (PUCHAR)A->Tx + MCP_COUNT * sizeof(MCP_DESC);
    A->TxBuffer = A->RxBuffer + MCP_COUNT * MCP_BUFFER;

    /* Disable existing DMA before resetting or replacing any hardware pointers. */
    if (!McpSetMaster(A, FALSE) || McpRead(A, MCP_POWER2) == MAXULONG)
        return STATUS_DEVICE_NOT_READY;

    McpWrite(A, MCP_IRQ_MASK, 0);
    McpWrite(A, MCP_TX_CONTROL, 0);
    McpWrite(A, MCP_RX_CONTROL, 0);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_RESET | MCP_DMA_HOLD);
    McpWrite(A, MCP_MAC_RESET, 0xf3);
    McpDelay(100);
    McpWrite(A, MCP_MAC_RESET, 0);
    McpDelay(100);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_HOLD);
    McpWrite(A, MCP_POWER2, McpRead(A, MCP_POWER2) & ~0xf11UL);
    Power = McpRead(A, MCP_POWER_STATE);
    McpWrite(A, MCP_POWER_STATE, Power | 0x8000);
    McpDelay(10);
    McpWrite(A, MCP_POWER_STATE, McpRead(A, MCP_POWER_STATE) | 0x100);

    High = McpRead(A, MCP_MAC_HIGH);
    Low = McpRead(A, MCP_MAC_LOW);
    for (i = 0; i < 4; i++)
        Mac[i] = (UCHAR)(High >> (8 * i));
    Mac[4] = (UCHAR)Low;
    Mac[5] = (UCHAR)(Low >> 8);
    if ((Mac[0] & 1) || !(Mac[0] | Mac[1] | Mac[2] | Mac[3] | Mac[4] | Mac[5]))
        return STATUS_DEVICE_NOT_READY;

    /* Find the actual PHY rather than assuming Apple wired it to address 1. */
    for (i = 0; i < 32; i++)
    {
        if (McpMii(A, (UCHAR)i, 2, FALSE, &Id1) &&
            McpMii(A, (UCHAR)i, 3, FALSE, &Id2) &&
            (Id1 || Id2) && Id1 != 0xffff && Id2 != 0xffff)
            break;
    }
    if (i == 32)
        return STATUS_DEVICE_NOT_READY;
    A->Phy = (UCHAR)i;
    if (!McpMii(A, A->Phy, 0, FALSE, &Control))
        return STATUS_DEVICE_NOT_READY;
    if (Control & 0x0c00)
    {
        Control &= ~0x0c00;
        if (Control & 0x1000)
            Control |= 0x0200;
        if (!McpMii(A, A->Phy, 0, TRUE, &Control))
            return STATUS_DEVICE_NOT_READY;
    }

    RtlZeroMemory((PVOID)A->Rx, MCP_RING_BYTES);
    for (i = 0; i < MCP_COUNT; i++)
        McpArmRx(A, i);

    McpWrite(A, MCP_TX_CONFIG, 0x8000);
    McpWrite(A, MCP_STATUS, 0);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3 | MCP_DMA_RESET | MCP_DMA_HOLD);
    McpDelay(10);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3 | MCP_DMA_HOLD);
    McpWrite(A, MCP_VLAN_CONTROL, 0);
    McpWrite(A, MCP_SETUP6, 0);
    McpWrite(A, MCP_MAC_HIGH, High);
    McpWrite(A, MCP_MAC_LOW, Low & 0xffff);
    Address = McpPhysical((PVOID)A->Rx);
    McpWrite(A, MCP_RX_RING_HI, (ULONG)(Address >> 32));
    McpWrite(A, MCP_RX_RING_LO, (ULONG)Address);
    Address = McpPhysical((PVOID)A->Tx);
    McpWrite(A, MCP_TX_RING_HI, (ULONG)(Address >> 32));
    McpWrite(A, MCP_TX_RING_LO, (ULONG)Address);
    McpWrite(A, MCP_RING_SIZE, ((MCP_COUNT - 1) << 16) | (MCP_COUNT - 1));
    McpWrite(A, MCP_RX_BUFSIZE, 1500 + 64);
    Power = McpRead(A, MCP_POWER_STATE);
    McpWrite(A, MCP_POWER_STATE, Power | 0x8000);
    McpDelay(10);
    McpWrite(A, MCP_POWER_STATE, McpRead(A, MCP_POWER_STATE) | 0x100);
    McpWrite(A, MCP_SETUP1, 0x16070f);
    McpWrite(A, MCP_SETUP2, 0x16);
    McpWrite(A, MCP_SETUP6, 3);
    McpWrite(A, MCP_STATUS, ((ULONG)A->Phy << 24) | 0x140000);
    McpWrite(A, MCP_SETUP4, 8);
    McpWrite(A, MCP_WOL_CONTROL, 0);
    McpWrite(A, MCP_MC_HIGH, BasicNicMulticast ? 1 : 0xffffffff);
    McpWrite(A, MCP_MC_LOW, BasicNicMulticast ? 0 : 0xffff);
    McpWrite(A, MCP_MC_MASK_HIGH, BasicNicMulticast ? 0 : 0xffffffff);
    McpWrite(A, MCP_MC_MASK_LOW, BasicNicMulticast ? 0 : 0xffff);
    McpWrite(A, MCP_RX_FILTER, 0x007f0000 | 0x20);
    McpWrite(A, MCP_PHY_STATUS, 0xf);
    McpWrite(A, MCP_IRQ_STATUS, 0x1ff);

    KeMemoryBarrier();
    if (!McpSetMaster(A, TRUE))
    {
        McpShutdown(A);
        return STATUS_DEVICE_NOT_READY;
    }
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3);
    McpDelay(10);
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3 | MCP_DMA_ENABLE);
    McpUpdateLink(A);
    return STATUS_SUCCESS;
}

static VOID NTAPI
McpReleaseRx(PVOID Context, ULONG Handle)
{
    PMCP_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;

    if (!(Handle & TRANSMIT_HANDLE) && Index < MCP_COUNT && A->RxHeld[Index])
        McpArmRx(A, Index);
}

static NTSTATUS NTAPI
McpGetRx(PVOID Context, PULONG Handle, PVOID* Packet, PULONG Length)
{
    PMCP_ADAPTER A = Context;
    ULONG i, Index, Size, Interrupts;
    USHORT Flags;

    if ((A->LinkPoll++ & 0xff) == 0)
        McpUpdateLink(A);
    Interrupts = McpRead(A, MCP_IRQ_STATUS) & 0x1ff;
    if (Interrupts)
        McpWrite(A, MCP_IRQ_STATUS, Interrupts);

    for (i = 0; i < MCP_COUNT; i++)
    {
        Index = A->RxNext;
        if (A->RxHeld[Index])
            break;
        Flags = A->Rx[Index].Flags;
        if (Flags & MCP_OWN)
            break;
        KeMemoryBarrier();
        Size = A->Rx[Index].Length & MCP_RX_LEN_MASK;
        A->RxNext = (Index + 1) % MCP_COUNT;
        /* V2 hardware reports one class of length errors with an extra byte. */
        if ((Flags & 0x4300) == 0x4300 && Size)
        {
            Flags &= ~MCP_RX_ERROR;
            Size--;
        }
        if ((Flags & MCP_RX_VALID) && !(Flags & MCP_RX_ERROR) &&
            Size >= MCP_MIN_FRAME && Size <= MCP_MAX_FRAME)
        {
            A->RxHeld[Index] = TRUE;
            A->RxLength[Index] = (USHORT)Size;
            *Handle = Index;
            *Packet = A->RxBuffer + Index * MCP_BUFFER;
            *Length = Size;
            return STATUS_SUCCESS;
        }
        McpArmRx(A, Index);
    }
    return STATUS_IO_TIMEOUT;
}

static NTSTATUS NTAPI
McpGetTx(PVOID Context, PULONG Handle)
{
    PMCP_ADAPTER A = Context;

    if (A->TxReserved || (A->Tx[A->TxNext].Flags & MCP_OWN))
        return STATUS_IO_TIMEOUT;
    KeMemoryBarrier();
    A->TxReserved = TRUE;
    *Handle = A->TxNext | TRANSMIT_HANDLE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
McpSendTx(PVOID Context, ULONG Handle, ULONG Length)
{
    PMCP_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS, i;
    volatile MCP_DESC* D;
    ULONG64 Address;
    PUCHAR Buffer;

    if (!(Handle & TRANSMIT_HANDLE) || Index != A->TxNext || !A->TxReserved)
        return STATUS_INVALID_PARAMETER;
    A->TxReserved = FALSE;
    if (Length < MCP_MIN_FRAME || Length > MCP_MAX_FRAME)
        return STATUS_INVALID_PARAMETER;

    Buffer = A->TxBuffer + Index * MCP_BUFFER;
    if (Length < MCP_TX_PAD)
    {
        RtlZeroMemory(Buffer + Length, MCP_TX_PAD - Length);
        Length = MCP_TX_PAD;
    }
    D = &A->Tx[Index];
    Address = McpPhysical(Buffer);
    D->AddressHigh = (ULONG)(Address >> 32);
    D->AddressLow = (ULONG)Address;
    D->Vlan = 0;
    D->Length = (USHORT)(Length - 1);
    KeMemoryBarrier();
    D->Flags = MCP_OWN | MCP_TX_LAST;
    KeMemoryBarrier();
    A->TxNext = (Index + 1) % MCP_COUNT;
    McpWrite(A, MCP_DMA_CONTROL, MCP_DMA_V3 | MCP_DMA_KICK);

    if (Handle & TRANSMIT_ASYNC)
        return STATUS_SUCCESS;
    for (i = 0; i < 1000; i++)
    {
        if (!(D->Flags & MCP_OWN))
            return (D->Flags & MCP_TX_ERROR) ? STATUS_DEVICE_DATA_ERROR : STATUS_SUCCESS;
        McpDelay(10);
    }
    return STATUS_IO_TIMEOUT;
}

static PVOID NTAPI
McpPacketAddress(PVOID Context, ULONG Handle)
{
    PMCP_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;

    if (Index >= MCP_COUNT)
        return NULL;
    return (Handle & TRANSMIT_HANDLE ? A->TxBuffer : A->RxBuffer) + Index * MCP_BUFFER;
}

static ULONG NTAPI
McpPacketLength(PVOID Context, ULONG Handle)
{
    PMCP_ADAPTER A = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;

    if (Index >= MCP_COUNT)
        return 0;
    return (Handle & TRANSMIT_HANDLE) ? MCP_MAX_FRAME : A->RxLength[Index];
}

BOOLEAN
BasicNicBindMcp79(PDEBUG_DEVICE_DESCRIPTOR Device, PKDNET_EXTENSIBILITY_EXPORTS Exports)
{
    if (!McpDevice(Device))
        return FALSE;

    Exports->KdInitializeController = McpInitialize;
    Exports->KdShutdownController = McpShutdown;
    Exports->KdGetRxPacket = McpGetRx;
    Exports->KdReleaseRxPacket = McpReleaseRx;
    Exports->KdGetTxPacket = McpGetTx;
    Exports->KdSendTxPacket = McpSendTx;
    Exports->KdGetPacketAddress = McpPacketAddress;
    Exports->KdGetPacketLength = McpPacketLength;
    Exports->KdGetHardwareContextSize = McpContextSize;
    Device->Memory.Length = McpContextSize(Device);
    Device->Memory.MaxEnd.QuadPart = MCP_DMA_MAX;
    return TRUE;
}
