/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the real SVGA II backend against a synthetic device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef NDEBUG
#undef NDEBUG
#endif
#define MmGetPhysicalAddress(p) ((PHYSICAL_ADDRESS){0x100000})
#include "../../../drivers/directx/virtualdisplay/vmsvga.c"
static ULONG Fifo[16384], Registers[64], Index, Updates, CursorShapes, Blits, GmrPages, Remaps;
static UCHAR Frame[4*1024*768];
static BOOLEAN Stuck;
BOOLEAN VdispReadPci(PDXGK_INTERFACE Interface, PUCHAR Pci)
{
    (void)Interface;memset(Pci,0,256);Pci[0]=0xad;Pci[1]=0x15;Pci[2]=5;Pci[3]=4;Pci[4]=3;
    return TRUE;
}
BOOLEAN VdispBar(PDXGK_INTERFACE Interface,const UCHAR *Pci,ULONG Bar,
                 BOOLEAN Port,PHYSICAL_ADDRESS *Address,PULONG Length)
{
    (void)Interface;(void)Pci;
    if(Bar==0 && Port){Address->QuadPart=0x1000;*Length=16;return TRUE;}
    if(Bar==1 && !Port){Address->QuadPart=(intptr_t)Frame;*Length=sizeof(Frame);return TRUE;}
    if(Bar==2 && !Port){Address->QuadPart=(intptr_t)Fifo;*Length=sizeof(Fifo);return TRUE;}
    return FALSE;
}
VOID VdispDelay(VOID) {}
ULONG READ_REGISTER_ULONG(PULONG p) { return *p; }
VOID WRITE_REGISTER_ULONG(PULONG p,ULONG v) { *p=v; }
ULONG READ_PORT_ULONG(PULONG p)
{
    assert((uintptr_t)p==0x1001);
    return Registers[Index];
}
VOID WRITE_PORT_ULONG(PULONG p,ULONG v)
{
    if((uintptr_t)p==0x1000){assert(v<64);Index=v;return;}
    assert((uintptr_t)p==0x1001);
    Registers[Index]=v;
    if(Index==SVGA_REG_SYNC)
    {
        if(Stuck){Registers[SVGA_REG_BUSY]=1;return;}
        Registers[SVGA_REG_BUSY]=0;
        while(Fifo[3]!=Fifo[2])
        {
            ULONG Words[16384], Count=0;
            do {
                assert(Count < RTL_NUMBER_OF(Words));
                Words[Count++]=Fifo[Fifo[3]/4];
                Fifo[3]+=4;if(Fifo[3]==Fifo[1])Fifo[3]=Fifo[0];
            } while(Fifo[3]!=Fifo[2]);
            switch(Words[0])
            {
                case SVGA_CMD_UPDATE:
                    assert(Count==5 && Words[1]==0 && Words[2]==0 &&
                           Words[3]==1024 && Words[4]==768);
                    ++Updates;
                    break;
                case SVGA_CMD_DEFINE_GMR2:
                    assert(Count==3 && Words[1]==0);
                    GmrPages=Words[2];
                    break;
                case SVGA_CMD_REMAP_GMR2:
                    assert(Count==5+GmrPages && Words[1]==0 && Words[2]==0 &&
                           Words[3]==0 && Words[4]==GmrPages);
                    for (ULONG i=0;i<GmrPages;++i) assert(Words[5+i]==0x100+i);
                    ++Remaps;
                    break;
                case SVGA_CMD_DEFINE_ALPHA_CURSOR:
                    assert(Count==10 && Words[1]==0 && Words[4]==2 && Words[5]==2 &&
                           Words[6]==0xff010203 && Words[8]==0xff040506);
                    ++CursorShapes;
                    break;
                case SVGA_CMD_DEFINE_GMRFB:
                    assert(Count==13 && Words[1]==0 && Words[2]==0 &&
                           Words[3]==4096 && Words[4]==(32|(24<<8)) &&
                           Words[5]==SVGA_CMD_BLIT_GMRFB_TO_SCREEN &&
                           Words[10]==1024 && Words[11]==768 && Words[12]==0);
                    ++Blits;
                    break;
                default: assert(0);
            }
        }
    }
}
int main(void)
{
    DXGK_INTERFACE Interface=0;
    SOFTGPU_PLATFORM_CONFIG Config={0};
    VDISP_CONTEXT *Context;
    Registers[SVGA_REG_MAX_WIDTH]=1920;Registers[SVGA_REG_MAX_HEIGHT]=1200;
    Registers[SVGA_REG_WIDTH]=1024;Registers[SVGA_REG_HEIGHT]=768;
    Registers[SVGA_REG_RED]=0xff0000;Registers[SVGA_REG_GREEN]=0xff00;Registers[SVGA_REG_BLUE]=0xff;
    Registers[SVGA_REG_PITCH]=4096;Registers[SVGA_REG_VRAM_SIZE]=sizeof(Frame);
    Registers[SVGA_REG_MEM_SIZE]=sizeof(Fifo);
    assert(VdispOpen(&Interface,&Config,&Context)==STATUS_SUCCESS);
    assert(Config.ScanoutSize==sizeof(Frame) && Config.ScanoutPitch==4096);
    Fifo[2]=Fifo[3]=Fifo[1]-8;
    assert(VdispRefresh(Context)==STATUS_SUCCESS && Updates==2);
    for(unsigned i=0;i<100;++i)assert(VdispRefresh(Context)==STATUS_SUCCESS);
    assert(Updates==102);
    Stuck=TRUE;
    assert(VdispRefresh(Context)==STATUS_IO_TIMEOUT);
    assert(VdispClose(Context)==STATUS_SUCCESS && !Registers[SVGA_REG_ENABLE] &&
           !Registers[SVGA_REG_CONFIG_DONE]);
    /* Recovery retains a live firmware mode if native probing fails. */
    Registers[SVGA_REG_ENABLE]=1;Registers[SVGA_REG_BPP]=24;
    assert(VdispOpen(&Interface,&Config,&Context)==STATUS_IO_TIMEOUT && !Context);
    assert(Registers[SVGA_REG_ENABLE]==1 && Registers[SVGA_REG_BPP]==24 &&
           !Registers[SVGA_REG_CONFIG_DONE]);
    Stuck=FALSE;
    Registers[SVGA_REG_CAPABILITIES]=SVGA_CAP_EXTENDED_FIFO|SVGA_CAP_ALPHA_CURSOR|SVGA_CAP_GMR2;
    Registers[SVGA_REG_GMR_MAX_IDS]=8;Registers[SVGA_REG_GMRS_MAX_PAGES]=1024;
    Fifo[SVGA_FIFO_CAPABILITIES]=SVGA_FIFO_CAP_CURSOR_BYPASS_3|
                                 SVGA_FIFO_CAP_SCREEN_OBJECT|SVGA_FIFO_CAP_GMR2;
    assert(VdispOpen(&Interface,&Config,&Context)==STATUS_SUCCESS);
    assert(Context->PresentPrimary && Context->UpdatePointer && Remaps==1 && GmrPages==768);
    SOFTGPU_DEVICE Device={0};
    Device.PlatformContext=Context;Device.PointerShapeValid=TRUE;Device.PointerVisible=TRUE;
    Device.PointerWidth=Device.PointerHeight=2;Device.PointerShapeGeneration=1;
    Device.PointerX=123;Device.PointerY=456;
    Device.PointerPixels[0]=0xff010203;Device.PointerPixels[64]=0xff040506;
    assert(Context->UpdatePointer(&Device)==STATUS_SUCCESS && CursorShapes==1);
    assert(Fifo[SVGA_FIFO_CURSOR_ON]==1 && Fifo[SVGA_FIFO_CURSOR_X]==123 &&
           Fifo[SVGA_FIFO_CURSOR_Y]==456);
    Device.PointerVisible=FALSE;
    assert(Context->UpdatePointer(&Device)==STATUS_SUCCESS && CursorShapes==1 &&
           Fifo[SVGA_FIFO_CURSOR_ON]==0);
    Frame[9]=42;
    assert(Context->PresentPrimary(&Device,Frame,sizeof(Frame),4096,1024,768)==STATUS_SUCCESS &&
           Blits==1 && Context->HardwareFrame==1);
    assert(((UCHAR*)CONTAINING_RECORD(Context,SVGA_CONTEXT,Base)->Dma)[9]==42);
    ULONG Before=Updates;
    assert(VdispRefresh(Context)==STATUS_SUCCESS && Updates==Before);
    Context->HardwareFrame=0;
    assert(VdispRefresh(Context)==STATUS_SUCCESS && Updates==Before+1);
    assert(VdispClose(Context)==STATUS_SUCCESS && !GmrPages && Registers[SVGA_REG_ENABLE]==1);
    puts("SVGA II: legacy FIFO, failed-start mode restore, GMR2 blit, hardware cursor and teardown PASS");
    return 0;
}
