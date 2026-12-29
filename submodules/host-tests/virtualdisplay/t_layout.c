/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OS 8 startup geometry and virtual display protocol boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef uint32_t ULONG, *PULONG;
typedef size_t SIZE_T;
typedef uint64_t ULONGLONG;
typedef uint16_t USHORT;
typedef int BOOLEAN;
#define TRUE 1
#define FALSE 0
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#include "../../../sdk/include/libernt/drivers/bootvid/startup_layout.h"
#include "../../../drivers/directx/virtualdisplay/viogpu_protocol.h"
#include "../../../drivers/directx/virtualdisplay/svga_fifo.h"

int main(void)
{
    static const ULONG Dimensions[][2] = {
        {640,480},{800,600},{1024,768},{1920,1080},{3840,2160},
        {600,800},{320,240},{128,16},{1,16},{UINT32_MAX,UINT32_MAX}
    };
    for (unsigned i = 0; i < sizeof(Dimensions)/sizeof(Dimensions[0]); ++i)
    {
        ULONG w = Dimensions[i][0], h = Dimensions[i][1];
        INBV_STARTUP_RECT logo, bar;
        assert(InbvStartupLayout(w,h,216,180,&logo,&bar));
        assert(logo.Width && logo.Height);
        assert(logo.X == (w-logo.Width)/2 && logo.Y == (h-logo.Height)/2);
        assert(bar.X == (w-bar.Width)/2 && bar.Y > logo.Y+logo.Height);
        assert(bar.Width <= w && bar.Height <= h-bar.Y);
        ULONG last = 0;
        for (ULONG p = 0; p <= 10000; ++p)
        {
            ULONG n = InbvStartupFilledWidth(bar.Width, p);
            assert(n >= last && n <= bar.Width);
            last = n;
        }
        assert(last == bar.Width);
        assert(InbvStartupFilledWidth(bar.Width, UINT32_MAX) == bar.Width);
    }
    INBV_STARTUP_RECT logo, bar;
    assert(!InbvStartupLayout(0,480,216,180,&logo,&bar));
    assert(!InbvStartupLayout(640,15,216,180,&logo,&bar));
    assert(!InbvStartupLayout(640,480,0,180,&logo,&bar));
    assert(InbvStartupStatusBuffersFit(1920,1080,UINT32_MAX));
    assert(!InbvStartupStatusBuffersFit(0,1080,UINT32_MAX));
    assert(!InbvStartupStatusBuffersFit(1920,0,UINT32_MAX));
    assert(InbvStartupStatusBuffersFit(UINT32_MAX/4,4,UINT32_MAX));
    assert(!InbvStartupStatusBuffersFit(UINT32_MAX/4+1,1,UINT32_MAX));
    assert(!InbvStartupStatusBuffersFit(65536,65536,UINT32_MAX));
#if SIZE_MAX > UINT32_MAX
    assert(InbvStartupStatusBuffersFit(UINT32_MAX,UINT32_MAX,SIZE_MAX));
#endif
    assert(sizeof(VG_HEADER)==24 && sizeof(VG_DISPLAY_INFO)==408);
    assert(sizeof(VG_CREATE)==40 && sizeof(VG_ATTACH_BACKING)==48);
    assert(sizeof(VG_SCANOUT)==48 && sizeof(VG_TRANSFER_REQUEST)==56);
    assert(sizeof(VG_FLUSH_REQUEST)==48 && sizeof(VG_DESCRIPTOR)==16);
    assert(sizeof(VG_AVAIL)==20 && sizeof(VG_USED)==68);
    ULONG out = 0;
    assert(VgCapabilityRange(4096, 32, 56, 56));
    assert(!VgCapabilityRange(4096, UINT32_MAX, 56, 56));
    assert(!VgCapabilityRange(4096, 4090, 56, 56));
    assert(!VgCapabilityRange(4096, 0, 55, 56));
    assert(VgNotifyRange(4096, 4, 1023, &out) && out==4092);
    assert(!VgNotifyRange(4096, 4, 1024, &out));
    assert(!VgNotifyRange(UINT32_MAX, UINT32_MAX, 65535, &out));
    assert(!VgNotifyRange(4096, 3, 1, &out));
    assert(VgDisplaySize(1920,1080,&out) && out==8294400);
    assert(!VgDisplaySize(UINT32_MAX,480,&out));
    assert(!VgDisplaySize(1280,0,&out));
    assert(SvgaFifoAdvance(65536,65532,20,&out) && out==16);
    assert(SvgaFifoAdvance(65536,16,24,&out) && out==20);
    assert(!SvgaFifoAdvance(65536,17,20,&out));
    assert(!SvgaFifoAdvance(65536,16,65536,&out));
    assert(!SvgaFifoAdvance(8,16,16,&out));
    puts("Startup layout, progress, VirtIO wire sizes/capability bounds and SVGA FIFO: PASS");
    return 0;
}
