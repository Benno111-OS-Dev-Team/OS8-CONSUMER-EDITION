/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the real SVGA II backend against a synthetic device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../../drivers/directx/virtualdisplay/vmsvga.c"
static ULONG Fifo[16384], Registers[64], Index, Updates;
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
        ULONG Words[5];
        for(unsigned i=0;i<5;++i){
            assert(Fifo[3]!=Fifo[2]);
            Words[i]=Fifo[Fifo[3]/4];
            Fifo[3]+=4;if(Fifo[3]==Fifo[1])Fifo[3]=Fifo[0];
        }
        assert(Fifo[2]==Fifo[3] && Words[0]==1 && Words[1]==0 && Words[2]==0 &&
               Words[3]==1024 && Words[4]==768);
        ++Updates;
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
    assert(VdispRefresh(Context)==STATUS_SUCCESS && Updates==1);
    for(unsigned i=0;i<100;++i)assert(VdispRefresh(Context)==STATUS_SUCCESS);
    assert(Updates==101);
    Stuck=TRUE;
    assert(VdispRefresh(Context)==STATUS_IO_TIMEOUT);
    assert(VdispClose(Context)==STATUS_SUCCESS && !Registers[SVGA_REG_ENABLE] &&
           !Registers[SVGA_REG_CONFIG_DONE]);
    puts("SVGA II real backend: initialization, FIFO wrapping, updates, timeout and teardown PASS");
    return 0;
}
