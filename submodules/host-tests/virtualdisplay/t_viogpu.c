/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the real VirtIO GPU backend against a synthetic device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../../drivers/directx/virtualdisplay/viogpu.c"

static _Alignas(8) UCHAR Common[56], Notify[4];
static ULONG Commands, BadResponse, DropResponse, Expected = VG_GET_DISPLAY_INFO;
static ULONG LastCommand;
static BOOLEAN BadCaps;
static ULONGLONG FramePhysical;
static ULONG FrameLength;

static VOID Put32(UCHAR *p, ULONG v) { memcpy(p,&v,4); }
static ULONG Get32(const UCHAR *p) { ULONG v;memcpy(&v,p,4);return v; }
static ULONGLONG Get64(const UCHAR *p) { ULONGLONG v;memcpy(&v,p,8);return v; }
BOOLEAN VdispReadPci(PDXGK_INTERFACE Interface, PUCHAR Pci)
{
    (void)Interface;
    memset(Pci,0,256);
    Pci[0]=0xf4;Pci[1]=0x1a;Pci[2]=0x50;Pci[3]=0x10;Pci[4]=6;Pci[6]=0x10;
    Pci[0x34]=0x40;Pci[0x40]=9;Pci[0x41]=0x50;Pci[0x42]=16;Pci[0x43]=1;
    Pci[0x44]=0;Put32(Pci+0x48,BadCaps?0xffffffff:0);Put32(Pci+0x4c,56);
    Pci[0x50]=9;Pci[0x52]=20;Pci[0x53]=2;Pci[0x54]=1;Put32(Pci+0x5c,4);
    Put32(Pci+0x60,2);
    return TRUE;
}
BOOLEAN VdispBar(PDXGK_INTERFACE Interface,const UCHAR *Pci,ULONG Bar,
                 BOOLEAN Port,PHYSICAL_ADDRESS *Address,PULONG Length)
{
    (void)Interface;(void)Pci;
    assert(!Port);
    if(Bar>1)return FALSE;
    Address->QuadPart=(intptr_t)(Bar?Notify:Common);*Length=Bar?4:56;return TRUE;
}
VOID VdispDelay(VOID) {}
UCHAR READ_REGISTER_UCHAR(PUCHAR p) { return *p; }
USHORT READ_REGISTER_USHORT(PUSHORT p)
{
    USHORT n;
    if((PUCHAR)p==Common+24 && Get32(Common+20)==11)return 8;
    memcpy(&n,p,2);return n;
}
ULONG READ_REGISTER_ULONG(PULONG p)
{
    if((PUCHAR)p==Common+4)return 1;
    return Get32((PUCHAR)p);
}
VOID WRITE_REGISTER_UCHAR(PUCHAR p,UCHAR v) { *p=v; }
VOID WRITE_REGISTER_ULONG(PULONG p,ULONG v) { Put32((PUCHAR)p,v); }
VOID WRITE_REGISTER_USHORT(PUSHORT p,USHORT v)
{
    memcpy(p,&v,2);
    if((PUCHAR)p!=Notify)return;
    assert(v==0);
    if(DropResponse)return;
    VG_DESCRIPTOR *d=(PVOID)(uintptr_t)Get64(Common+32);
    VG_AVAIL *a=(PVOID)(uintptr_t)Get64(Common+40);
    VG_USED *used=(PVOID)(uintptr_t)Get64(Common+48);
    VG_HEADER *req=(PVOID)(uintptr_t)d[0].Address;
    VG_HEADER *resp=(PVOID)(uintptr_t)d[1].Address;
    assert(d[0].Flags==VG_DESC_NEXT && d[0].Next==1);
    assert(d[1].Flags==VG_DESC_WRITE && a->Index==(USHORT)(used->Index+1));
    assert(a->Ring[used->Index%VG_QUEUE_SIZE]==0);
    assert(req->Flags==VG_FENCE && req->Fence==Commands+1);
    if(Expected)assert(req->Type==Expected);
    LastCommand=req->Type;
    ++Commands;
    resp->Type=VG_OK;resp->Flags=VG_FENCE;resp->Fence=req->Fence;
    switch(req->Type)
    {
        case VG_GET_DISPLAY_INFO:
            assert(d[0].Length==sizeof(VG_HEADER));
            assert(d[1].Length==sizeof(VG_DISPLAY_INFO));
            resp->Type=VG_OK_DISPLAY_INFO;
            ((VG_DISPLAY_INFO*)resp)->Displays[0]=(VG_DISPLAY){{0,0,1280,720},1,0};
            Expected=VG_CREATE_2D;break;
        case VG_CREATE_2D:
            assert(d[0].Length==sizeof(VG_CREATE));
            assert(((VG_CREATE*)req)->Width==1280 && ((VG_CREATE*)req)->Height==720 &&
                   ((VG_CREATE*)req)->Format==VG_FORMAT_BGRX);
            Expected=VG_ATTACH;break;
        case VG_ATTACH:
            assert(d[0].Length==sizeof(VG_ATTACH_BACKING));
            FramePhysical=((VG_ATTACH_BACKING*)req)->Address;
            FrameLength=((VG_ATTACH_BACKING*)req)->Length;
            assert(FramePhysical && FrameLength==1280*720*4);
            Expected=VG_SET_SCANOUT;break;
        case VG_SET_SCANOUT:
            assert(d[0].Length==sizeof(VG_SCANOUT));
            assert(((VG_SCANOUT*)req)->Resource==1);
            Expected=VG_TRANSFER;break;
        case VG_TRANSFER:
            assert(((VG_TRANSFER_REQUEST*)req)->Rect.Width==1280);
            Expected=VG_FLUSH;break;
        case VG_FLUSH:
            Expected=VG_TRANSFER;break;
        default:assert(0);
    }
    used->Ring[used->Index%VG_QUEUE_SIZE].Id=0;
    used->Ring[used->Index%VG_QUEUE_SIZE].Length=BadResponse?0:d[1].Length;
    ++used->Index;
}
int main(void)
{
    SOFTGPU_PLATFORM_CONFIG Config={0};
    VDISP_CONTEXT *Context;
    DXGK_INTERFACE Interface=0;
    BadCaps=TRUE;
    assert(VdispOpen(&Interface,&Config,&Context)==STATUS_DEVICE_CONFIGURATION_ERROR && !Context);
    BadCaps=FALSE;
    memset(Common,0,sizeof(Common));
    assert(VdispOpen(&Interface,&Config,&Context)==STATUS_SUCCESS);
    assert(Context && Config.Width==1280 && Config.Height==720 &&
           Config.ScanoutSize==FrameLength && (uintptr_t)Config.ScanoutShadow==FramePhysical);
    assert(Commands==6 && LastCommand==VG_FLUSH);
    for(unsigned i=0;i<32;++i)assert(VdispRefresh(Context)==STATUS_SUCCESS);
    assert(Commands==70);
    BadResponse=TRUE;
    assert(VdispRefresh(Context)==STATUS_DEVICE_PROTOCOL_ERROR);
    assert(VdispRefresh(Context)==STATUS_DEVICE_NOT_READY);
    assert(VdispClose(Context)==STATUS_SUCCESS);
    BadResponse=FALSE;Commands=0;Expected=VG_GET_DISPLAY_INFO;DropResponse=TRUE;
    memset(Common,0,sizeof(Common));
    assert(VdispOpen(&Interface,&Config,&Context)==STATUS_IO_TIMEOUT && !Context);
    puts("VirtIO GPU real backend: initialization, repeated queue wraps, malformed response, timeout and teardown PASS");
    return 0;
}
