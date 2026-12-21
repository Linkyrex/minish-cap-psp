/* Frame output: the GBA picture, stretched to the whole 480x272 screen. */
#include "psp_sys.h"
#include "port_ppu.h"
#include "port_gba_mem.h"
#include "port_hdma.h"
#include "platform_3ds.h"
#include "platform_psp.h"
#include "ppu_ge_psp.h"
#include "settings_psp.h"
#include "overlay_psp.h"
#include "xbrz_psp.h"
#include "virtuappu.h"
#include "cpu/mode1.h"
#include <string.h>
#include <stdio.h>

static uint32_t __attribute__((aligned(64))) sList[0x40000 / 4];
static uint32_t __attribute__((aligned(64))) sPicture[256 * 160]; /* software renderer */
typedef struct { uint16_t u, v; int16_t x, y, z; } Vtx;

/* VRAM: three 5551 screens; 8888: the last two GBA pictures, their mix, and a
 * picture scaled in width only */
#define SCREEN(i) ((i) * 0x44000)
#define VRAM_GBA(i) (0xCC000 + (i) * 0x28000)
#define VRAM_MIX 0x11C000
#define VRAM_WIDE 0x144000
#define TEXTURE(off) ((const void*)(0x04000000 + (off)))
#define VRAM_CPU(off) ((void*)(0x44000000 + (off)))
static int sDraw, sPicked;
static unsigned sFrames, sFallbacks;
static bool sXbrzReady;
int gPspForceSoftware, gPspCompare;

void Port_PPU_Init(SDL_Window* w) {
    (void)w;
    VirtuaPPUMode1GbaMemory memory = { gIoMem, gVram, gBgPltt, gObjPltt, gOamMem };
    virtuappu_mode1_bind_gba_memory(&memory);
    virtuappu_registers.frame_width = 240;
    virtuappu_registers.frame_height = 160;
    virtuappu_registers.frame_pitch = 256;
    virtuappu_registers.mode = 1;
    virtuappu_mode1_set_output_buffer(sPicture, 256);
    sceGuInit();
    sceGuStart(GU_DIRECT, sList);
    sceGuDrawBuffer(GU_PSM_5551, (void*)SCREEN(0), 512);
    sceGuDispBuffer(480, 272, (void*)SCREEN(0), 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuScissor(0, 0, 480, 272);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuFinish();
    sceGuSync(0, 0);
    memset(VRAM_CPU(0), 0, 0x200000);
    sceDisplaySetMode(0, 480, 272);
    sceDisplaySetFrameBuf(VRAM_CPU(SCREEN(0)), 512, PSP_DISPLAY_PIXEL_FORMAT_5551, PSP_DISPLAY_SETBUF_IMMEDIATE);
    Ge_Init();
    sXbrzReady = Xbrz_Init();
}

static void BlitTo(const void* tex, int psm, int tw, int th, int tbw, int sw, int sh, int dx, int dy, int dw, int dh, int filter) {
    sceGuSendCommandi(0xD4, (dy << 10) | dx);
    sceGuSendCommandi(0xD5, ((dy + dh - 1) << 10) | (dx + dw - 1));
    sceGuTexMode(psm, 0, 0, GU_FALSE);
    sceGuTexImage(0, tw, th, tbw, tex);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(filter, filter);
    sceGuTexFlush();
    /* narrow columns keep the texture cache warm */
    const int cols = 8;
    Vtx* v = sceGuGetMemory(cols * 2 * sizeof(Vtx));
    for (int i = 0; i < cols; ++i) {
        v[i * 2] = (Vtx){ (uint16_t)(sw * i / cols), 0, (int16_t)(dx + dw * i / cols), (int16_t)dy, 0 };
        v[i * 2 + 1] = (Vtx){ (uint16_t)(sw * (i + 1) / cols), (uint16_t)sh, (int16_t)(dx + dw * (i + 1) / cols), (int16_t)(dy + dh), 0 };
    }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, cols * 2, 0, v);
}

#define Blit(tex, psm, tw, th, tbw, sw, sh, dw, dh, filter) BlitTo(tex, psm, tw, th, tbw, sw, sh, 0, 0, dw, dh, filter)

typedef struct { uint16_t u, v; uint32_t color; int16_t x, y, z, pad; } Strip;

/* Scales one direction exactly: every target row (or column) is the average of
 * the source area it covers, so a moving detail keeps its size and brightness.
 * Where two source rows meet, the second is blended over the first. */
static void ScaleExact(const void* tex, int tw, int tbw, bool rows, int from, int to, int across, int acrossTo, int dx, int dy) {
    Strip* v = sceGuGetMemory((to + from) * 2 * (int)sizeof(Strip));
    int n = 0, plain = 0;
    sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
    sceGuTexImage(0, tw, 256, tbw, tex);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB); /* alpha comes from the vertices */
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < to; ++i) {
            const int begin = i * from, end = begin + from; /* in 1/to source rows */
            int s = begin / to;
            uint32_t alpha = 255;
            if (pass == 1) {
                const int over = end - (s + 1) * to;
                if (over <= 0)
                    continue;
                ++s;
                alpha = (uint32_t)((over * 255 + from / 2) / from);
            }
            const uint32_t color = alpha << 24 | 0xffffff;
            if (rows) {
                v[n++] = (Strip){ 0, (uint16_t)s, color, (int16_t)dx, (int16_t)(dy + i), 0, 0 };
                v[n++] = (Strip){ (uint16_t)across, (uint16_t)(s + 1), color, (int16_t)(dx + acrossTo), (int16_t)(dy + i + 1), 0, 0 };
            } else {
                v[n++] = (Strip){ (uint16_t)s, 0, color, (int16_t)(dx + i), (int16_t)dy, 0, 0 };
                v[n++] = (Strip){ (uint16_t)(s + 1), (uint16_t)across, color, (int16_t)(dx + i + 1), (int16_t)(dy + acrossTo), 0, 0 };
            }
        }
        if (pass == 0)
            plain = n;
    }
    const int type = GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D;
    sceGuDisable(GU_BLEND);
    sceGuDrawArray(GU_SPRITES, type, plain, 0, v);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDrawArray(GU_SPRITES, type, n - plain, 0, v + plain);
    sceGuDisable(GU_BLEND);
}
static void FullScissor(int w, int h) {
    sceGuSendCommandi(0xD4, 0);
    sceGuSendCommandi(0xD5, ((h - 1) << 10) | (w - 1));
}

static void Send(void) {
    sceGuFinish();
    sceKernelDcacheWritebackAll();
    sceGuSendList(GU_TAIL, sList, NULL);
}
static void Start(void) {
    sceGuStart(GU_SEND, sList);
    sceGuSendCommandi(0x15, 0); /* drawing region: off-screen targets are taller than the screen */
    sceGuSendCommandi(0x16, (511 << 10) | 511);
}

/* The GE hands the picture to main memory, the CPU filters it there. Both keep
 * it in buffers that wrap around, at background 1's scroll position (xbrz_psp.h). */
static int sXbrzX, sXbrzY;
static const void* XbrzPicture(const void* gba) {
    uint16_t* in = Xbrz_Input();
    sceGuDrawBufferList(GU_PSM_5551, (void*)VRAM_WIDE, 256);
    Blit(gba, GU_PSM_8888, 256, 256, 256, 240, 160, 240, 160, GU_NEAREST);
    const int x = (gIoMem[0x14] | gIoMem[0x15] << 8) & (XBRZ_IN_STRIDE - 1), y = (gIoMem[0x16] | gIoMem[0x17] << 8) & (XBRZ_IN_ROWS - 1);
    const int wl = x + 240 > XBRZ_IN_STRIDE ? XBRZ_IN_STRIDE - x : 240, ht = y + 160 > XBRZ_IN_ROWS ? XBRZ_IN_ROWS - y : 160;
    for (int i = 0; i < 4; ++i) { /* in up to four pieces where the buffer wraps around */
        const int right = i & 1, low = i >> 1, cw = right ? 240 - wl : wl, ch = low ? 160 - ht : ht;
        if (cw > 0 && ch > 0)
            sceGuCopyImage(GU_PSM_5551, right ? wl : 0, low ? ht : 0, cw, ch, 256, (void*)(0x04000000 + VRAM_WIDE),
                           right ? 0 : x, low ? 0 : y, XBRZ_IN_STRIDE, in);
    }
    sceGuTexSync();
    Send();
    sceGuSync(0, 0);
    sceKernelDcacheInvalidateRange(in, XBRZ_IN_STRIDE * XBRZ_IN_ROWS * 2);
    sXbrzX = x;
    sXbrzY = y;
    const void* out = Xbrz_Run(240, 160, x, y, 7000);
    Start();
    return out;
}

/* Its result to the screen: narrow columns, cut where the buffer wraps around (the GE wraps the rows) */
static void BlitXbrz(const uint16_t* pixels, int dx, int dy, int dw, int dh) {
    typedef struct { float u, v, x, y, z; } Exact;
    const int x = sXbrzX * 2, y = sXbrzY * 2;
    const float scale = 480.0f / dw;
    sceGuSendCommandi(0xD4, (dy << 10) | dx);
    sceGuSendCommandi(0xD5, ((dy + dh - 1) << 10) | (dx + dw - 1));
    sceGuTexMode(GU_PSM_5551, 0, 0, GU_FALSE);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_REPEAT);
    const int wrap = (int)((XBRZ_OUT_STRIDE - x) / scale + 0.999f); /* the first column behind the wrap */
    for (int a = 0, b; a < dw; a = b) {
        b = a + 60 > dw ? dw : a + 60;
        if (a < wrap && b > wrap)
            b = wrap;
        const float from = a >= wrap ? x + a * scale - XBRZ_OUT_STRIDE : x + a * scale;
        const int base = from < 8 ? 0 : ((int)from - 1) & ~7;
        sceGuTexImage(0, 512, 512, XBRZ_OUT_STRIDE, pixels + base);
        sceGuTexFlush();
        Exact* v = sceGuGetMemory(2 * sizeof(Exact));
        v[0] = (Exact){ from - base, (float)y, (float)(dx + a), (float)dy, 0 };
        v[1] = (Exact){ from - base + (b - a) * scale, (float)(y + 320), (float)(dx + b), (float)(dy + dh), 0 };
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, NULL, v);
    }
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
}

static void SoftwareRender(void) {
    const int mode = gIoMem[0] & 7;
    virtuappu_registers.mode = (mode == 1 || mode == 2) ? 2 : 1;
    virtuappu_render_frame();
}

static void Compare(void) {
    const uint32_t* ge = VRAM_CPU(VRAM_GBA(sPicked));
    unsigned bad = 0, far = 0;
    int fx = 0, fy = 0;
    for (int y = 0; y < 160; ++y)
        for (int x = 0; x < 240; ++x) {
            const uint32_t s = sPicture[y * 256 + x];
            const uint32_t g = ge[y * 256 + x];
            const int dr = (int)((s >> 3) & 31) - ((g >> 3) & 31), dg = (int)((s >> 11) & 31) - ((g >> 11) & 31),
                      db = (int)((s >> 19) & 31) - ((g >> 19) & 31);
            const int m = dr * dr + dg * dg + db * db;
            if (m) { if (!bad) { fx = x; fy = y; } ++bad; }
            if (m > 12) ++far;
        }
    if (far > 8) {
        static int dumps;
        Psp_Log("[cmp] frame %u: %u differ, %u clearly, first %d,%d dispcnt %04x bldcnt %04x\n", sFrames, bad, far, fx, fy,
                *(const uint16_t*)gIoMem, *(const uint16_t*)(gIoMem + 0x50));
        if (dumps < 60 && sFrames % 10 == 0) {
            char n[40];
            snprintf(n, sizeof(n), "cmp%05u.raw", sFrames);
            SceUID f = sceIoOpen(n, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
            for (int y = 0; y < 160; ++y) sceIoWrite(f, ge + y * 256, 960);
            for (int y = 0; y < 160; ++y) sceIoWrite(f, sPicture + y * 256, 960);
            sceIoClose(f);
            ++dumps;
        }
    }
}

void Port_PPU_PresentFrame(void) {
    uint64_t t = Platform3DS_SystemTick();
    ++sFrames;
    virtuappu_mode1_pre_line_callback = port_hdma_has_active_channels() ? port_hdma_step_line : NULL;
    virtuappu_mode1_bg2x_hdma_strobe = port_hdma_dest_overlaps(gIoMem + 0x28, gIoMem + 0x2c) != 0;
    virtuappu_mode1_bg2y_hdma_strobe = port_hdma_dest_overlaps(gIoMem + 0x2c, gIoMem + 0x30) != 0;

    /* Recorded first, sent after the cache is written back: with GU_DIRECT the
     * GE would already read tiles and vertices that are still in the CPU cache. */
    const int previous = sPicked;
    sPicked ^= 1;
    Start();
    bool ge = !gPspForceSoftware && Ge_RenderGba((void*)VRAM_GBA(sPicked), 256);
    if (!ge) {
        ++sFallbacks;
        ++gPspPerf.fallbacks;
        if (!gPspForceSoftware) {
            static const char* last;
            if (last != gGeFallbackReason) Psp_Log("[ge] frame %u software: %s\n", sFrames, gGeFallbackReason);
            last = gGeFallbackReason;
        }
        port_hdma_vblank_reset();
        SoftwareRender();
        sceGuDrawBufferList(GU_PSM_8888, (void*)VRAM_GBA(sPicked), 256);
        sceGuDisable(GU_BLEND);
        sceGuDisable(GU_STENCIL_TEST);
        sceGuDisable(GU_ALPHA_TEST);
        sceGuEnable(GU_TEXTURE_2D);
        Blit(sPicture, GU_PSM_8888, 256, 256, 256, 240, 160, 240, 160, GU_NEAREST);
    }
    const void* gba = TEXTURE(VRAM_GBA(sPicked));
    if (gPsp.motionBlend) { /* a share of the previous picture, like the GBA's slow screen */
        const unsigned share = gPsp.motionBlend == 1 ? 0x40 : 0x70;
        sceGuDrawBufferList(GU_PSM_8888, (void*)VRAM_MIX, 256);
        Blit(gba, GU_PSM_8888, 256, 256, 256, 240, 160, 240, 160, GU_NEAREST);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, share * 0x010101u, (0xff - share) * 0x010101u);
        Blit(TEXTURE(VRAM_GBA(previous)), GU_PSM_8888, 256, 256, 256, 240, 160, 240, 160, GU_NEAREST);
        sceGuDisable(GU_BLEND);
        gba = TEXTURE(VRAM_MIX);
    }
    static const struct { short x, y, w, h; } area[] = { { 0, 0, 480, 272 }, { 36, 0, 408, 272 }, { 120, 56, 240, 160 } };
    const int x = area[gPsp.screen].x, y = area[gPsp.screen].y, w = area[gPsp.screen].w, h = area[gPsp.screen].h;
    const bool sharp = gPsp.picture == PICTURE_SHARP && gPsp.screen != SCREEN_1_1;
    const bool wide = sharp && w != 480; /* not a whole multiple: width needs the same care */
    if (wide) {
        sceGuDrawBufferList(GU_PSM_8888, (void*)VRAM_WIDE, 512);
        FullScissor(w, 160);
        ScaleExact(gba, 256, 256, false, 240, w, 160, 160, 0, 0);
    }
    const bool xbrz = gPsp.picture == PICTURE_XBRZ && gPsp.screen != SCREEN_1_1 && sXbrzReady;
    if (xbrz)
        gba = XbrzPicture(gba);
    sDraw = (sDraw + 1) % 3;
    sceGuDrawBufferList(GU_PSM_5551, (void*)SCREEN(sDraw), 512);
    if (gPsp.screen != SCREEN_STRETCHED) {
        sceGuSendCommandi(0xD4, 0);
        sceGuSendCommandi(0xD5, (271 << 10) | 479);
        sceGuClearColor(0);
        sceGuClear(GU_COLOR_BUFFER_BIT);
    }
    if (xbrz) {
        BlitXbrz(gba, x, y, w, h);
    } else if (sharp) {
        FullScissor(480, 272);
        ScaleExact(wide ? TEXTURE(VRAM_WIDE) : gba, wide ? 512 : 256, wide ? 512 : 256, true, 160, h, wide ? w : 240, w, x, y);
    } else {
        BlitTo(gba, GU_PSM_8888, 256, 256, 256, 240, 160, x, y, w, h,
               gPsp.picture == PICTURE_SMOOTH && gPsp.screen != SCREEN_1_1 ? GU_LINEAR : GU_NEAREST);
    }
    Overlay_Lines(x, y, x + w, y + h);
    Overlay_Speed();
    Menu_Draw();
    Send();
    uint64_t g = Platform3DS_SystemTick();
    sceGuSync(0, 0);
    uint64_t e = Platform3DS_SystemTick();
    gPspPerf.ge += e - g;
    gPspPerf.draw += g - t;
    if (g - t > gPspPerf.drawMax) gPspPerf.drawMax = (uint32_t)(g - t);
    if (gPspCompare && ge) {
        port_hdma_vblank_reset();
        SoftwareRender();
        Compare();
    }
    Psp_AutoplayFrame(VRAM_CPU(SCREEN(sDraw)), 480, 272, 512);
    sceDisplaySetFrameBuf(VRAM_CPU(SCREEN(sDraw)), 512, PSP_DISPLAY_PIXEL_FORMAT_5551, PSP_DISPLAY_SETBUF_NEXTFRAME);
}
void Port_PPU_Shutdown(void) { sceGuTerm(); }
void Port_PPU_SetPresentIsFirstOfTick(bool f) { (void)f; }
