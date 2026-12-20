/* GBA picture drawn by the PSP graphics engine (GE).
 *
 * GBA 4bpp tiles + 16-colour banks map straight onto GE T4 textures + CLUT
 * banks: converting a tile is only an interleave of its rows into the GE's
 * swizzled block order, and GBA BGR555 is GE 5551 without the alpha bit.
 *
 * Painter's order, back to front. The frame buffer's alpha byte is the stencil:
 * bit 7 "the top pixel is a 2nd blend target", bit 6 "inside the object
 * window", bit 0 scratch. Windows and per-line register effects split the
 * picture into bands and intervals, drawn with the scissor. */
#include "psp_sys.h"
#include "ppu_ge_psp.h"
#include "platform_psp.h"
#include "port_gba_mem.h"
#include "port_hdma.h"
#include "virtuappu.h"
#include "cpu/mode1.h"
#include <string.h>
#include <math.h>

typedef struct { uint16_t u, v; int16_t x, y, z; } V2;
typedef struct { float u, v, x, y, z; } VF;
typedef struct {
    uint16_t dispcnt, pad[3], bgcnt[4], ofs[8], affine[16], winh[2], winv[2], winin, winout, mosaic, pad2, bldcnt, bldalpha,
        bldy, pad3;
} Regs;
_Static_assert(sizeof(Regs) == 0x58, "register layout");

static uint32_t sTex4[0x18000 / 4] __attribute__((aligned(64)));
static uint32_t sTex8[0x18000 / 4] __attribute__((aligned(64)));
static uint8_t sDone4[0x300], sDone8[0x300]; /* per 128-byte group */
static uint8_t sOpaque4[0xC00], sOpaque8[0x600];
static Regs sLine[160];
static uint16_t sClut[2][2][256] __attribute__((aligned(64))); /* [obj][8bpp] */

#define FADE_SLOTS 64
static uint16_t sFade[FADE_SLOTS][256] __attribute__((aligned(64)));
static uint32_t sFadeKey[FADE_SLOTS];
static int sFadeCount;

static uint8_t* sGeo; /* vertex memory */
static size_t sGeoSize, sGeoUsed;
const char* gGeFallbackReason = "";

typedef struct { const void* v; uint16_t count; uint8_t bank, bpp8, affine; } Run;
typedef struct { Run run[17]; int runs; } Layer;

typedef struct {
    int16_t x0, y0, x1, y1;
    uint8_t prio, semi, bank, bpp8, affine, window;
    uint16_t count;
    const void* v;
} Obj;
static Obj sObj[128];
static int sObjCount;

static void Cmd(int c, unsigned a) { sceGuSendCommandi(c, (int)a); }
static void Scissor(int x0, int y0, int x1, int y1) {
    Cmd(0xD4, ((unsigned)y0 << 10) | (unsigned)x0);
    Cmd(0xD5, ((unsigned)(y1 - 1) << 10) | (unsigned)(x1 - 1));
}

static void* GeoAlloc(size_t n) {
    n = (n + 15) & ~15u;
    if (sGeoUsed + n > sGeoSize)
        return NULL;
    void* p = sGeo + sGeoUsed;
    sGeoUsed += n;
    return p;
}

static void Convert4(unsigned g) {
    const uint32_t* s = (const uint32_t*)(gVram + g * 128);
    uint32_t* d = sTex4 + g * 32;
    sDone4[g] = 1;
    for (int t = 0; t < 4; ++t, s += 8) {
        uint32_t o = 0;
        for (int r = 0; r < 8; ++r) {
            uint32_t w = s[r];
            o |= w;
            d[r * 4 + t] = w;
        }
        sOpaque4[g * 4 + t] = o != 0;
    }
}
static void Convert8(unsigned g) {
    const uint32_t* s = (const uint32_t*)(gVram + g * 128);
    uint32_t* d = sTex8 + g * 32;
    sDone8[g] = 1;
    for (int t = 0; t < 2; ++t, s += 16) {
        uint32_t o = 0;
        for (int r = 0; r < 8; ++r) {
            uint32_t a = s[r * 2], b = s[r * 2 + 1];
            o |= a | b;
            d[r * 4 + t * 2] = a;
            d[r * 4 + t * 2 + 1] = b;
        }
        sOpaque8[g * 2 + t] = o != 0;
    }
}
static inline bool Tile4(unsigned n) { if (!sDone4[n >> 2]) Convert4(n >> 2); return sOpaque4[n]; }
static inline bool Tile8(unsigned n) { if (!sDone8[n >> 1]) Convert8(n >> 1); return sOpaque8[n]; }

static uint16_t sColorTable[0x8000];
const unsigned short* gPspColorTable;
static inline uint16_t Shown(unsigned c) { return gPspColorTable ? gPspColorTable[c & 0x7fff] : (uint16_t)(c & 0x7fff); }

/* All corrections go into one table of the 32768 GBA colours. A picture only
 * looks up its 512 palette entries, so they cost nothing noticeable. */
void Ge_SetColors(int on, float saturation, float contrast, float brightness) {
    if (!on) {
        gPspColorTable = NULL;
        return;
    }
    static float light[32];
    static uint8_t level[1024];
    for (int i = 0; i < 32; ++i) light[i] = powf((float)i / 31.0f, 2.2f);
    for (int i = 0; i < 1024; ++i) {
        float v = powf((float)i / 1023.0f, 1.0f / 2.2f);
        v = (v - 0.5f) * contrast + 0.5f;
        v = v <= 0.0f ? 0.0f : powf(v, 1.0f / brightness);
        v = v * 31.0f + 0.5f;
        level[i] = (uint8_t)(v > 31.0f ? 31 : (int)v);
    }
    for (unsigned c = 0; c < 0x8000; ++c) {
        const float in[3] = { light[c & 31], light[(c >> 5) & 31], light[c >> 10] };
        const float grey = 0.2126f * in[0] + 0.7152f * in[1] + 0.0722f * in[2];
        unsigned r = 0;
        for (int k = 0; k < 3; ++k) {
            float v = grey + (in[k] - grey) * saturation;
            v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
            r |= (unsigned)level[(int)(v * 1023.0f)] << (k * 5);
        }
        sColorTable[c] = (uint16_t)r;
    }
    gPspColorTable = sColorTable;
}

static void PublishPalettes(void) {
    for (int o = 0; o < 2; ++o) {
        const uint16_t* p = o ? gObjPltt : gBgPltt;
        for (int i = 0; i < 256; ++i) {
            uint16_t c = Shown(p[i]);
            sClut[o][0][i] = (i & 15) ? (c | 0x8000) : c;
            sClut[o][1][i] = i ? (c | 0x8000) : c;
        }
    }
    sFadeCount = 0;
}
static uint16_t FadeColor(uint16_t c, int mode, int evy) {
    unsigned r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    if (mode == 2) { r += ((31 - r) * evy) >> 4; g += ((31 - g) * evy) >> 4; b += ((31 - b) * evy) >> 4; }
    else { r -= (r * evy) >> 4; g -= (g * evy) >> 4; b -= (b * evy) >> 4; }
    return (uint16_t)((c & 0x8000) | r | (g << 5) | (b << 10));
}
static const uint16_t* Palette(int obj, int bpp8, int mode, int evy) {
    if (mode < 2 || evy == 0)
        return sClut[obj][bpp8];
    const uint32_t key = (uint32_t)(obj | (bpp8 << 1) | (mode << 2) | (evy << 4));
    for (int i = 0; i < sFadeCount; ++i)
        if (sFadeKey[i] == key)
            return sFade[i];
    const int i = sFadeCount < FADE_SLOTS ? sFadeCount++ : FADE_SLOTS - 1;
    sFadeKey[i] = key;
    for (int k = 0; k < 256; ++k)
        sFade[i][k] = FadeColor(sClut[obj][bpp8][k], mode, evy);
    return sFade[i];
}

/* GE state cache */
static const uint16_t* sCurClut;
static int sCurBank, sCurTex;
static void BindTexture(int bpp8) {
    if (sCurTex == bpp8)
        return;
    sCurTex = bpp8;
    sceGuTexMode(bpp8 ? GU_PSM_T8 : GU_PSM_T4, 0, 0, GU_TRUE);
    sceGuTexImage(0, 512, bpp8 ? 256 : 512, 512, bpp8 ? sTex8 : sTex4);
}
static void BindClut(const uint16_t* clut, int bank) {
    if (bank != sCurBank) {
        sceGuClutMode(GU_PSM_5551, 0, 0xff, bank);
        sCurBank = bank;
    }
    if (clut != sCurClut) {
        sceGuClutLoad(16, clut);
        sCurClut = clut;
    }
}

/* One text background for lines y0..y1-1, grouped by palette bank. */
static bool BuildBg(const Regs* r, int bg, int y0, int y1, Layer* out) {
    static struct { uint16_t u, v; int16_t x, y; uint8_t bank, flip; } tmp[32 * 22];
    int n = 0;
    uint16_t perBank[16] = { 0 };
    const unsigned cnt = r->bgcnt[bg];
    const int bpp8 = (cnt >> 7) & 1;
    const unsigned chr = ((cnt >> 2) & 3) * 0x4000u;
    const unsigned scr = ((cnt >> 8) & 31) * 0x800u;
    const bool wide = (cnt >> 14) & 1, tall = (cnt >> 15) & 1;
    const unsigned hofs = r->ofs[bg * 2] & 511, vofs = r->ofs[bg * 2 + 1] & 511;
    out->runs = 0;
    for (int y = y0 - (int)((y0 + vofs) & 7); y < y1; y += 8) {
        const unsigned ty = ((unsigned)(y + (int)vofs) >> 3) & (tall ? 63 : 31);
        const unsigned rowBase = scr + ((ty >> 5) ? (wide ? 0x1000u : 0x800u) : 0) + (ty & 31) * 64;
        unsigned tx = hofs >> 3;
        for (int x = -(int)(hofs & 7); x < 240; x += 8, ++tx) {
            const unsigned a = rowBase + ((wide && (tx & 32)) ? 0x800u : 0) + (tx & 31) * 2;
            if (a >= 0x10000u)
                continue;
            const unsigned e = *(const uint16_t*)(gVram + a);
            unsigned t = e & 1023;
            int bank;
            if (bpp8) {
                t += chr >> 6;
                if (t >= 0x400 || !Tile8(t))
                    continue;
                bank = 0;
            } else {
                t += chr >> 5;
                if (t >= 0x800 || !Tile4(t))
                    continue;
                bank = (int)(e >> 12);
            }
            tmp[n].u = (uint16_t)((t & 63) * 8);
            tmp[n].v = (uint16_t)((t >> 6) * 8);
            tmp[n].x = (int16_t)x;
            tmp[n].y = (int16_t)y;
            tmp[n].bank = (uint8_t)bank;
            tmp[n].flip = (uint8_t)((e >> 10) & 3);
            ++perBank[bank];
            ++n;
        }
    }
    if (n == 0)
        return true;
    V2* base = GeoAlloc((size_t)n * 2 * sizeof(V2));
    if (!base)
        return false;
    V2* at[16];
    for (int b = 0; b < 16; ++b) {
        at[b] = base;
        if (perBank[b]) {
            out->run[out->runs++] = (Run){ base, (uint16_t)(perBank[b] * 2), (uint8_t)b, (uint8_t)bpp8 };
            base += perBank[b] * 2;
        }
    }
    for (int i = 0; i < n; ++i) {
        V2* v = at[tmp[i].bank];
        at[tmp[i].bank] = v + 2;
        const unsigned fx = (tmp[i].flip & 1) ? 8 : 0, fy = (tmp[i].flip & 2) ? 8 : 0;
        v[0].u = (uint16_t)(tmp[i].u + fx); v[0].v = (uint16_t)(tmp[i].v + fy);
        v[0].x = tmp[i].x; v[0].y = tmp[i].y; v[0].z = 0;
        v[1].u = (uint16_t)(tmp[i].u + 8 - fx); v[1].v = (uint16_t)(tmp[i].v + 8 - fy);
        v[1].x = (int16_t)(tmp[i].x + 8); v[1].y = (int16_t)(tmp[i].y + 8); v[1].z = 0;
    }
    return true;
}

/* Rotated/scaled background 2. Registers must be constant over the picture. */
static bool BuildAffineBg(const Regs* r, int bg, Layer* out) {
    out->runs = 0;
    const int16_t* m = (const int16_t*)&r->affine[(bg - 2) * 8];
    const unsigned cnt = r->bgcnt[bg];
    const uint32_t rawX = (uint16_t)m[4] | ((uint32_t)(uint16_t)m[5] << 16), rawY = (uint16_t)m[6] | ((uint32_t)(uint16_t)m[7] << 16);
    const float rx = (float)((int32_t)(rawX << 4) >> 4) / 256.0f, ry = (float)((int32_t)(rawY << 4) >> 4) / 256.0f;
    const float pa = m[0] / 256.0f, pb = m[1] / 256.0f, pc = m[2] / 256.0f, pd = m[3] / 256.0f;
    const float det = pa * pd - pb * pc;
    const int size = 16 << (cnt >> 14);
    const bool wrap = (cnt >> 13) & 1;
    if (det == 0)
        return false;
    const float ia = pd / det, ib = -pb / det, ic = -pc / det, id = pa / det;
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (int i = 0; i < 4; ++i) {
        const float x = (i & 1) ? 240 : 0, y = (i & 2) ? 160 : 0;
        const float tx = rx + pa * x + pb * y, ty = ry + pc * x + pd * y;
        if (tx < minx) minx = tx;
        if (tx > maxx) maxx = tx;
        if (ty < miny) miny = ty;
        if (ty > maxy) maxy = ty;
    }
    int c0 = (int)(minx / 8) - 2, c1 = (int)(maxx / 8) + 2, l0 = (int)(miny / 8) - 2, l1 = (int)(maxy / 8) + 2;
    if (!wrap) {
        if (c0 < 0) c0 = 0;
        if (l0 < 0) l0 = 0;
        if (c1 > size) c1 = size;
        if (l1 > size) l1 = size;
    }
    if (c0 >= c1 || l0 >= l1)
        return true;
    if ((c1 - c0) * (l1 - l0) > 4096)
        return false;
    const uint8_t* map = gVram + ((cnt >> 8) & 31) * 0x800u;
    const unsigned chr = ((cnt >> 2) & 3) * 256u;
    VF* f = GeoAlloc((size_t)(c1 - c0) * (size_t)(l1 - l0) * 6 * sizeof(VF));
    VF* const first = f;
    if (!f)
        return false;
    for (int l = l0; l < l1; ++l) {
        const uint8_t* row = map + (l & (size - 1)) * size;
        for (int c = c0; c < c1;) {
            const unsigned t = chr + row[c & (size - 1)];
            if (t >= 1024 || !Tile8(t)) { ++c; continue; }
            int n = 1; /* join neighbours that are also neighbours in the texture */
            while (c + n < c1 && ((t + (unsigned)n) & 63) && chr + row[(c + n) & (size - 1)] == t + (unsigned)n && t + (unsigned)n < 1024) {
                Tile8(t + (unsigned)n);
                ++n;
            }
            const float x0 = (float)(c * 8) - rx, y0 = (float)(l * 8) - ry, x1 = x0 + (float)(n * 8), y1 = y0 + 8;
            const float u = (float)((t & 63) * 8), v = (float)((t >> 6) * 8), u1 = u + (float)(n * 8), v1 = v + 8;
            const VF a = { u, v, ia * x0 + ib * y0 + 0.45f, ic * x0 + id * y0 + 0.45f, 0 };
            const VF b = { u1, v, ia * x1 + ib * y0 + 0.45f, ic * x1 + id * y0 + 0.45f, 0 };
            const VF d = { u, v1, ia * x0 + ib * y1 + 0.45f, ic * x0 + id * y1 + 0.45f, 0 };
            const VF e = { u1, v1, ia * x1 + ib * y1 + 0.45f, ic * x1 + id * y1 + 0.45f, 0 };
            f[0] = a; f[1] = b; f[2] = d; f[3] = b; f[4] = e; f[5] = d;
            f += 6;
            c += n;
        }
    }
    if (f > first)
        out->run[out->runs++] = (Run){ first, (uint16_t)(f - first), 0, 1, 1 };
    return true;
}

static bool BuildObjects(const Regs* r) {
    static const uint8_t W[3][4] = { { 8, 16, 32, 64 }, { 16, 32, 32, 64 }, { 8, 8, 16, 32 } };
    static const uint8_t H[3][4] = { { 8, 16, 32, 64 }, { 8, 8, 16, 32 }, { 16, 32, 32, 64 } };
    const bool oneD = (r->dispcnt >> 6) & 1;
    sObjCount = 0;
    for (int i = 127; i >= 0; --i) {
        const uint16_t a0 = gOamMem[i * 4], a1 = gOamMem[i * 4 + 1], a2 = gOamMem[i * 4 + 2];
        const bool affine = (a0 >> 8) & 1, dbl = (a0 >> 9) & 1;
        const unsigned shape = a0 >> 14, mode = (a0 >> 10) & 3;
        if ((!affine && dbl) || shape == 3 || mode == 3)
            continue;
        if (mode == 2 && !(r->dispcnt & 0x8000))
            continue;
        const int w = W[shape][a1 >> 14], h = H[shape][a1 >> 14];
        const int bw = (affine && dbl) ? w * 2 : w, bh = (affine && dbl) ? h * 2 : h;
        int y = a0 & 255, x = a1 & 511;
        if (y >= 160) y -= 256;
        if (x >= 240) x -= 512;
        if (x + bw <= 0 || y + bh <= 0)
            continue;
        if ((a0 & 0x1000) && (r->mosaic >> 8)) { gGeFallbackReason = "object mosaic"; return false; }
        const int bpp8 = (a0 >> 13) & 1;
        const int tw = w / 8, th = h / 8;
        const unsigned base = a2 & 1023;
        Obj* o = &sObj[sObjCount];
        *o = (Obj){ (int16_t)x, (int16_t)y, (int16_t)(x + bw), (int16_t)(y + bh), (uint8_t)((a2 >> 10) & 3), mode == 1,
                    (uint8_t)(bpp8 ? 0 : a2 >> 12), (uint8_t)bpp8, affine, mode == 2, 0, NULL };
        float ia = 1, ib = 0, ic = 0, id = 1;
        if (affine) {
            const unsigned g = ((a1 >> 9) & 31) * 16;
            const float pa = (int16_t)gOamMem[g + 3], pb = (int16_t)gOamMem[g + 7], pc = (int16_t)gOamMem[g + 11],
                        pd = (int16_t)gOamMem[g + 15];
            const float det = pa * pd - pb * pc;
            if (det == 0)
                continue;
            const float k = 256.0f / det;
            ia = pd * k; ib = -pb * k; ic = -pc * k; id = pa * k;
        }
        /* worst case: every tile row crosses one texture-row boundary */
        V2* v = NULL; VF* f = NULL;
        if (affine) f = GeoAlloc((size_t)th * 2 * 6 * sizeof(VF)); else v = GeoAlloc((size_t)th * 2 * 2 * sizeof(V2));
        if (!v && !f) { gGeFallbackReason = "geometry memory"; return false; }
        o->v = affine ? (const void*)f : (const void*)v;
        const bool hf = !affine && ((a1 >> 12) & 1), vf = !affine && ((a1 >> 13) & 1);
        const unsigned step = bpp8 ? 2 : 1;
        for (int ty = 0; ty < th; ++ty) {
            unsigned idx = (base + (oneD ? (unsigned)(ty * tw) * step : (unsigned)ty * 32u)) & 1023;
            int tx = 0;
            while (tx < tw) {
                const unsigned n = bpp8 ? 1024 + (idx >> 1) : 2048 + idx;
                int run = 64 - (int)(n & 63);
                if (run > tw - tx) run = tw - tx;
                const unsigned last = bpp8 ? 1536 : 3072;
                if (n + (unsigned)run > last) run = (int)(last - n);
                bool opaque = false;
                for (int k = 0; k < run; ++k)
                    opaque |= bpp8 ? Tile8(n + (unsigned)k) : Tile4(n + (unsigned)k);
                if (opaque) {
                    const int u = (int)(n & 63) * 8, tv = (int)(n >> 6) * 8, len = run * 8;
                    if (affine) {
                        const float lx0 = (float)(tx * 8 - w / 2), ly0 = (float)(ty * 8 - h / 2);
                        const float lx1 = lx0 + (float)len, ly1 = ly0 + 8;
                        const float cx = (float)(x + bw / 2) + 0.45f, cy = (float)(y + bh / 2) + 0.45f;
                        const VF a = { u, tv, cx + ia * lx0 + ib * ly0, cy + ic * lx0 + id * ly0, 0 };
                        const VF b = { u + len, tv, cx + ia * lx1 + ib * ly0, cy + ic * lx1 + id * ly0, 0 };
                        const VF c = { u, tv + 8, cx + ia * lx0 + ib * ly1, cy + ic * lx0 + id * ly1, 0 };
                        const VF d = { u + len, tv + 8, cx + ia * lx1 + ib * ly1, cy + ic * lx1 + id * ly1, 0 };
                        *f++ = a; *f++ = b; *f++ = c; *f++ = b; *f++ = d; *f++ = c;
                        o->count += 6;
                    } else {
                        const int px = x + (hf ? w - tx * 8 - len : tx * 8), py = y + (vf ? h - ty * 8 - 8 : ty * 8);
                        v[0] = (V2){ (uint16_t)(u + (hf ? len : 0)), (uint16_t)(tv + (vf ? 8 : 0)), (int16_t)px, (int16_t)py, 0 };
                        v[1] = (V2){ (uint16_t)(u + (hf ? 0 : len)), (uint16_t)(tv + (vf ? 0 : 8)), (int16_t)(px + len),
                                     (int16_t)(py + 8), 0 };
                        v += 2;
                        o->count += 2;
                    }
                }
                tx += run;
                idx = (idx + (unsigned)run * step) & 1023;
                if (run <= 0) break;
            }
        }
        if (o->count)
            ++sObjCount;
    }
    return true;
}

static int WindowControl(const Regs* r, int line, int x, bool any) {
    if (!any)
        return 0x3f;
    for (int w = 0; w < 2; ++w) {
        if (!(r->dispcnt & (0x2000u << w)))
            continue;
        unsigned t = r->winv[w] >> 8, b = r->winv[w] & 255, l = r->winh[w] >> 8, rr = r->winh[w] & 255;
        if (b > 160) b = 160;
        if (rr > 240) rr = 240;
        const bool iny = t > b ? ((unsigned)line >= t || (unsigned)line < b) : ((unsigned)line >= t && (unsigned)line < b);
        const bool inx = l > rr ? ((unsigned)x >= l || (unsigned)x < rr) : ((unsigned)x >= l && (unsigned)x < rr);
        if (iny && inx)
            return (r->winin >> (w * 8)) & 0x3f;
    }
    return (r->dispcnt & 0x8000) ? -1 : (r->winout & 0x3f);
}

static void DrawRun(const Run* run) {
    BindTexture(run->bpp8);
    BindClut(sCurClut, run->bpp8 ? 0 : run->bank);
    if (run->affine) {
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, run->count, 0, run->v);
        return;
    }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, run->count, 0, run->v);
}
static void DrawLayer(const Layer* l, int mode, int evy) {
    for (int i = 0; i < l->runs; ++i) {
        BindClut(Palette(0, l->run[i].bpp8, mode, evy), l->run[i].bpp8 ? 0 : l->run[i].bank);
        DrawRun(&l->run[i]);
    }
}
static void DrawObj(const Obj* o, int mode, int evy, int x0, int y0, int x1, int y1) {
    BindTexture(o->bpp8);
    BindClut(Palette(1, o->bpp8, mode, evy), o->bank);
    if (o->affine) {
        const int a = o->x0 > x0 ? o->x0 : x0, b = o->y0 > y0 ? o->y0 : y0, c = o->x1 < x1 ? o->x1 : x1,
                  d = o->y1 < y1 ? o->y1 : y1;
        if (a >= c || b >= d)
            return;
        Scissor(a, b, c, d);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, o->count, 0, o->v);
        Scissor(x0, y0, x1, y1);
    } else {
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, o->count, 0, o->v);
    }
}
enum { ST_TARGET2 = 0x80, ST_OBJWIN = 0x40, ST_SCRATCH = 0x01 };
static int sObjWindow = -1; /* -1 not in use, else draw only outside (0) / inside (1) */

/* testBits: bits compared; ref: their wanted value, also what is stored if write. */
static void Stencil(unsigned testBits, unsigned ref, bool write) {
    if (sObjWindow >= 0) {
        testBits |= ST_OBJWIN;
        if (sObjWindow) ref |= ST_OBJWIN;
    }
    sceGuStencilFunc(testBits ? GU_EQUAL : GU_ALWAYS, (int)ref, (int)testBits);
    sceGuStencilOp(GU_KEEP, GU_KEEP, write ? GU_REPLACE : GU_KEEP);
}
static void StencilPlain(bool target2) { Stencil(0, target2 ? ST_TARGET2 : 0, true); }
#define COLOR_OFF 0x00ffffffu

/* Blend where a 2nd target lies below, plain elsewhere. */
static void DrawBlended(const Layer* layer, bool target2) {
    Stencil(ST_TARGET2, 0, false);
    DrawLayer(layer, 0, 0);
    sceGuEnable(GU_BLEND);
    if (sObjWindow < 0 && !target2) {
        Stencil(ST_TARGET2, ST_TARGET2, false);
        sceGuStencilOp(GU_KEEP, GU_KEEP, GU_ZERO);
        DrawLayer(layer, 0, 0);
        sceGuDisable(GU_BLEND);
        return;
    }
    Stencil(ST_TARGET2, ST_TARGET2, false);
    DrawLayer(layer, 0, 0);
    sceGuDisable(GU_BLEND);
    sceGuPixelMask(COLOR_OFF);
    StencilPlain(target2);
    DrawLayer(layer, 0, 0);
    sceGuPixelMask(0);
}

/* One rectangle with constant registers and window control. */
static void DrawRegion(const Regs* r, const Layer* bg, int control, int x0, int y0, int x1, int y1) {
    const int effect = (control & 0x20) ? (r->bldcnt >> 6) & 3 : 0;
    int eva = r->bldalpha & 31, evb = (r->bldalpha >> 8) & 31, evy = r->bldy & 31;
    if (eva > 16) eva = 16;
    if (evb > 16) evb = 16;
    if (evy > 16) evy = 16;
    const unsigned fa = (unsigned)(eva * 255 / 16) * 0x010101u, fb = (unsigned)(evb * 255 / 16) * 0x010101u;
    Scissor(x0, y0, x1, y1);
    if (sObjWindow <= 0) {
        uint16_t back = Shown(gBgPltt[0]);
        if (effect >= 2 && (r->bldcnt & 0x20))
            back = FadeColor(back, effect, evy);
        const unsigned R = (back & 31), G = (back >> 5) & 31, B = (back >> 10) & 31;
        sceGuClearColor((R << 3 | R >> 2) | ((G << 3 | G >> 2) << 8) | ((B << 3 | B >> 2) << 16));
        sceGuClearStencil((r->bldcnt & 0x2000) ? ST_TARGET2 : 0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT);
    }
    if (sObjWindow == 0) { /* mark the object window */
        sObjWindow = -1;
        sceGuPixelMask(COLOR_OFF | ((0xffu & ~ST_OBJWIN) << 24));
        Stencil(0, ST_OBJWIN, true);
        for (int i = 0; i < sObjCount; ++i)
            if (sObj[i].window)
                DrawObj(&sObj[i], 0, 0, x0, y0, x1, y1);
        sceGuPixelMask(0);
        sObjWindow = 0;
    }
    sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, fa, fb);
    const int enable = (r->dispcnt >> 8) & control & 0x1f;
    /* the blended backgrounds so far and everything above the first of them;
     * NULL + priority stands for the objects of that priority */
    struct { const Layer* layer; int prio; } below[8];
    int belowCount = 0;
    for (int p = 3; p >= 0; --p) {
        for (int b = 3; b >= 0; --b) {
            if (!(enable & (1 << b)) || (r->bgcnt[b] & 3) != p || bg[b].runs == 0)
                continue;
            const bool t1 = (r->bldcnt >> b) & 1, t2 = (r->bldcnt >> (8 + b)) & 1;
            if (effect == 1 && t1) {
                if (belowCount) {
                    /* The GBA blends only the top two layers: under this one,
                     * put the plain colours back before blending. */
                    sceGuPixelMask(COLOR_OFF | ((0xffu & ~ST_SCRATCH) << 24));
                    Stencil(0, ST_SCRATCH, true);
                    DrawLayer(&bg[b], 0, 0);
                    sceGuPixelMask(0);
                    Stencil(ST_SCRATCH, ST_SCRATCH, false);
                    for (int i = 0; i < belowCount; ++i) {
                        if (below[i].layer) {
                            DrawLayer(below[i].layer, 0, 0);
                            continue;
                        }
                        for (int k = 0; k < sObjCount; ++k)
                            if (!sObj[k].window && sObj[k].prio == below[i].prio && sObj[k].y1 > y0 && sObj[k].y0 < y1)
                                DrawObj(&sObj[k], 0, 0, x0, y0, x1, y1);
                    }
                }
                DrawBlended(&bg[b], t2);
                if (belowCount) { /* drop the scratch bit */
                    sceGuPixelMask(COLOR_OFF | ((0xffu & ~ST_SCRATCH) << 24));
                    Stencil(0, 0, true);
                    DrawLayer(&bg[b], 0, 0);
                    sceGuPixelMask(0);
                }
                below[belowCount++].layer = &bg[b];
            } else {
                StencilPlain(t2);
                DrawLayer(&bg[b], t1 ? effect : 0, evy);
                if (belowCount)
                    below[belowCount++].layer = &bg[b];
            }
        }
        if (!(enable & 0x10))
            continue;
        const bool t1 = (r->bldcnt >> 4) & 1, t2 = (r->bldcnt >> 12) & 1;
        int state = -1;
        if (belowCount) {
            below[belowCount].layer = NULL;
            below[belowCount++].prio = p;
        }
        uint8_t list[128];
        int count = 0, blended = 0;
        for (int i = 0; i < sObjCount; ++i) {
            const Obj* o = &sObj[i];
            if (o->window || o->prio != p || o->y1 <= y0 || o->y0 >= y1 || o->x1 <= x0 || o->x0 >= x1)
                continue;
            list[count++] = (uint8_t)i;
            if (o->semi || (effect == 1 && t1)) {
                ++blended;
                continue;
            }
            if (state != 1) { StencilPlain(t2); state = 1; }
            DrawObj(o, t1 ? effect : 0, evy, x0, y0, x1, y1);
        }
        if (!blended)
            continue;
        /* Scratch bit = the front object here is a blended one. */
        sceGuPixelMask(COLOR_OFF | ((0xffu & ~ST_SCRATCH) << 24));
        for (int i = 0; i < count; ++i) {
            const Obj* o = &sObj[list[i]];
            Stencil(0, (o->semi || (effect == 1 && t1)) ? ST_SCRATCH : 0, true);
            DrawObj(o, 0, 0, x0, y0, x1, y1);
        }
        sceGuPixelMask(0);
        if (belowCount) { /* plain background colours below them */
            for (int q = 3; q >= p; --q)
                for (int b = 3; b >= 0; --b)
                    if ((enable & (1 << b)) && (r->bgcnt[b] & 3) == q) {
                        Stencil(ST_SCRATCH, ST_SCRATCH | (((r->bldcnt >> (8 + b)) & 1) ? ST_TARGET2 : 0), true);
                        DrawLayer(&bg[b], 0, 0);
                    }
        }
        for (int i = count - 1; i >= 0; --i) { /* front to back, each pixel once */
            const Obj* o = &sObj[list[i]];
            if (!(o->semi || (effect == 1 && t1)))
                continue;
            Stencil(ST_SCRATCH | ST_TARGET2, ST_SCRATCH, false);
            DrawObj(o, (effect >= 2 && t1) ? effect : 0, evy, x0, y0, x1, y1);
            sceGuEnable(GU_BLEND);
            Stencil(ST_SCRATCH | ST_TARGET2, ST_SCRATCH | ST_TARGET2, false);
            DrawObj(o, 0, 0, x0, y0, x1, y1);
            sceGuDisable(GU_BLEND);
            sceGuPixelMask(COLOR_OFF | ((unsigned)ST_OBJWIN << 24));
            Stencil(0, t2 ? ST_TARGET2 : 0, true);
            DrawObj(o, 0, 0, x0, y0, x1, y1);
            sceGuPixelMask(0);
        }
    }
}

void Ge_Init(void) {
    /* The 8 MB below the program: numerically GBA cartridge space, so it may
     * only hold data no engine pointer refers to. */
    sGeoSize = 1024 * 1024;
    SceUID id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "geometry", PSP_SMEM_Low, sGeoSize, NULL);
    sGeo = id >= 0 ? sceKernelGetBlockHeadAddr(id) : NULL;
    if (!sGeo)
        sGeoSize = 0;
    Psp_Log("geometry memory at %p\n", (void*)sGeo);
}

bool Ge_RenderGba(void* target, int stride) {
    const uint16_t dispcnt = *(const uint16_t*)gIoMem;
    const int mode = dispcnt & 7;
    const bool perLine = virtuappu_mode1_pre_line_callback != NULL;
    gGeFallbackReason = "";
    if (!sGeo || (dispcnt & 0x80)) { gGeFallbackReason = "blank"; return false; }
    const bool affineBg = mode != 0 && (dispcnt & 0x400);
    if (mode > 1) { gGeFallbackReason = "video mode"; return false; }
    if (virtuappu_mode1_obj_clip_enable) { gGeFallbackReason = "object clip"; return false; }
    for (int y = 0; y < (perLine ? 160 : 1); ++y) {
        if (perLine)
            virtuappu_mode1_pre_line_callback(y);
        memcpy(&sLine[y], gIoMem, sizeof(Regs));
        if (affineBg && y && memcmp(sLine[y].affine, sLine[0].affine, 16) != 0) {
            gGeFallbackReason = "per-line rotation";
            return false;
        }
        for (int b = 0; b < 4; ++b)
            if ((sLine[y].dispcnt & (0x100 << b)) && (sLine[y].bgcnt[b] & 0x40) && (sLine[y].mosaic & 0xff)) {
                gGeFallbackReason = "background mosaic";
                return false;
            }
    }
    memset(sDone4, 0, sizeof(sDone4));
    memset(sDone8, 0, sizeof(sDone8));
    sGeoUsed = 0;
    PublishPalettes();
    if ((dispcnt & 0x9000) ? !BuildObjects(&sLine[0]) : (sObjCount = 0, false))
        return false;

    sCurClut = NULL;
    sCurBank = sCurTex = -1;
    sceGuDrawBufferList(GU_PSM_8888, target, stride);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuAlphaFunc(GU_GREATER, 0, 0xff);
    sceGuEnable(GU_STENCIL_TEST);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();

    bool ok = true;
    Layer rotated = { .runs = 0 };
    if (affineBg)
        ok = BuildAffineBg(&sLine[0], 2, &rotated);
    for (int y0 = 0; y0 < 160 && ok;) {
        const Regs* r = &sLine[perLine ? y0 : 0];
        int y1 = 160;
        if (perLine)
            for (y1 = y0 + 1; y1 < 160 && memcmp(&sLine[y1], r, sizeof(Regs)) == 0; ++y1) {}
        Layer bg[4];
        for (int b = 0; b < 4; ++b) {
            bg[b].runs = 0;
            if (b == 2 && affineBg)
                bg[b] = rotated;
            else if (r->dispcnt & (0x100 << b) && !(mode == 1 && b == 3))
                ok = ok && BuildBg(r, b, y0, y1, &bg[b]);
        }
        const bool windows = (r->dispcnt & 0xE000) != 0;
        for (int wy0 = y0; wy0 < y1 && ok;) {
            /* split where a window starts or ends */
            int wy1 = y1;
            int edge[6], edges = 0;
            edge[edges++] = 0;
            if (windows)
                for (int w = 0; w < 2; ++w) {
                    if (!(r->dispcnt & (0x2000u << w)))
                        continue;
                    const int t = r->winv[w] >> 8, b = r->winv[w] & 255;
                    if (t > wy0 && t < wy1) wy1 = t;
                    if (b > wy0 && b < wy1) wy1 = b;
                    const int l = r->winh[w] >> 8, rr = r->winh[w] & 255;
                    if (l > 0 && l < 240) edge[edges++] = l;
                    if (rr > 0 && rr < 240) edge[edges++] = rr;
                }
            for (int i = 1; i < edges; ++i)
                for (int k = i; k > 0 && edge[k] < edge[k - 1]; --k) { int t = edge[k]; edge[k] = edge[k - 1]; edge[k - 1] = t; }
            edge[edges] = 240;
            int start = 0;
            for (int i = 0; i < edges; ++i) {
                const int c = WindowControl(r, wy0, edge[i], windows);
                if (i + 1 < edges && (edge[i + 1] == edge[i] || WindowControl(r, wy0, edge[i + 1], windows) == c))
                    continue;
                if (edge[i + 1] > start) {
                    if (c >= 0) {
                        DrawRegion(r, bg, c, start, wy0, edge[i + 1], wy1);
                    } else {
                        sObjWindow = 0;
                        DrawRegion(r, bg, r->winout & 0x3f, start, wy0, edge[i + 1], wy1);
                        sObjWindow = 1;
                        DrawRegion(r, bg, (r->winout >> 8) & 0x3f, start, wy0, edge[i + 1], wy1);
                        sObjWindow = -1;
                    }
                }
                start = edge[i + 1];
            }
            wy0 = wy1;
        }
        y0 = y1;
    }
    if (!ok)
        gGeFallbackReason = "geometry memory";
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    return ok;
}
