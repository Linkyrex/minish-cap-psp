/* 2x pixel-art scaling after the xBRZ algorithm by Zenju (GPL-3.0,
 * https://sourceforge.net/projects/xbrz/), written for the PSP.
 *
 * Filtering all 38400 pixels for every picture is expensive. Most of a picture is
 * the last one, shifted by the scrolling. So each 8x8 block whose surroundings
 * (2 pixels on each side, all the filter looks at) already existed in the last
 * picture takes the finished result from there.
 *
 * When the whole picture changes there is not enough time. Blocks past the time
 * limit show plain pixels and are filtered in one of the next pictures. */
#include "psp_sys.h"
#include "xbrz_psp.h"
#include "platform_psp.h"
#include <math.h>
#include <string.h>

enum { W = 240, H = 160, B = 8, S = B + 4, COLS = W / B, ROWS = H / B, TIME_LIMIT = 7000 /* microseconds */ };
typedef struct { uint32_t v; } __attribute__((packed)) Unaligned;
#define FIELDS 0x01F07C1Fu /* r, g, b, five bits each, ten apart */

static uint16_t *sIn[2], *sOut[2];
static uint8_t* sDist;
static int sCurIn, sCurOut;
static bool sValid;
static uint8_t sPlain[ROWS][COLS]; /* not filtered yet */
unsigned gXbrzBlocks, gXbrzFiltered, gXbrzMicros;

static inline uint32_t Spread(uint32_t c) { return (c & 0x1f) | ((c & 0x3e0) << 5) | ((c & 0x7c00) << 10); }
static inline uint16_t Pack(uint32_t s) { return (uint16_t)(0x8000u | (s & 0x1f) | ((s >> 5) & 0x3e0) | ((s >> 10) & 0x7c00)); }
/* Colour distance in YCbCr, from a table of the halved differences */
static inline int Dist(uint32_t a, uint32_t b) {
    const uint32_t d = a - b + 0x02008020u;
    return sDist[((d >> 1) & 31) | ((d >> 6) & 0x3e0) | ((d >> 11) & 0x7c00)];
}
static inline uint32_t Mix(uint32_t front, uint32_t back, uint32_t of32) {
    return ((front * of32 + back * (32 - of32)) >> 5) & FIELDS;
}

bool Xbrz_Init(void) {
    const unsigned in = XBRZ_IN_STRIDE * H * 2, out = XBRZ_OUT_STRIDE * H * 2 * 2;
    SceUID id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "xbrz", PSP_SMEM_Low, in * 2 + out * 2 + 0x8000 + 64, NULL);
    if (id < 0)
        return false;
    uint8_t* p = (uint8_t*)(((uintptr_t)sceKernelGetBlockHeadAddr(id) + 63) & ~63u);
    for (int i = 0; i < 2; ++i) {
        sIn[i] = (uint16_t*)p;
        p += in;
        sOut[i] = (uint16_t*)p;
        p += out;
    }
    sDist = p;
    memset(sOut[0], 0, out);
    memset(sOut[1], 0, out);
    for (int i = 0; i < 0x8000; ++i) {
        const float k = 2.0f * 255.0f / 31.0f;
        const float r = (float)((i & 31) - 16) * k, g = (float)(((i >> 5) & 31) - 16) * k, b = (float)((i >> 10) - 16) * k;
        const float y = 0.2627f * r + 0.6780f * g + 0.0593f * b;
        const float cb = 0.5f / (1.0f - 0.0593f) * (b - y), cr = 0.5f / (1.0f - 0.2627f) * (r - y);
        const float d = sqrtf(y * y + cb * cb + cr * cr);
        sDist[i] = d > 255.0f ? 255 : (uint8_t)d;
    }
    return true;
}

uint16_t* Xbrz_Input(void) { return sIn[sCurIn ^ 1]; }

enum { NONE, NORMAL, DOMINANT };
enum { TL, TR, BR, BL };

static void FilterBlock(const uint16_t* in, int bx, int by, uint16_t* out) {
    uint32_t px[S][S];
    uint8_t corner[S][S];
    memset(corner, 0, sizeof(corner));
    if (bx >= 2 && by >= 2 && bx + B + 2 <= W && by + B + 2 <= H) {
        const uint16_t* row = in + (by - 2) * XBRZ_IN_STRIDE + bx - 2;
        for (int y = 0; y < S; ++y, row += XBRZ_IN_STRIDE)
            for (int x = 0; x < S; ++x)
                px[y][x] = Spread(row[x]);
    } else {
        for (int y = 0; y < S; ++y) {
            int sy = by + y - 2;
            sy = sy < 0 ? 0 : sy >= H ? H - 1 : sy;
            for (int x = 0; x < S; ++x) {
                int sx = bx + x - 2;
                sx = sx < 0 ? 0 : sx >= W ? W - 1 : sx;
                px[y][x] = Spread(in[sy * XBRZ_IN_STRIDE + sx]);
            }
        }
    }
    /* Which corners of which pixels get blended: look at each 2x2 group f g / j k */
    for (int y = 1; y < B + 2; ++y) {
        const uint32_t *r0 = px[y - 1], *r1 = px[y], *r2 = px[y + 1], *r3 = px[y + 2];
        for (int x = 1; x < B + 2; ++x) {
            const uint32_t f = r1[x], g = r1[x + 1], j = r2[x], k = r2[x + 1];
            if ((f == g && j == k) || (f == j && g == k))
                continue;
            const int jg = Dist(r2[x - 1], f) + Dist(f, r0[x + 1]) + Dist(r3[x], k) + Dist(k, r1[x + 2]) + 4 * Dist(j, g);
            const int fk = Dist(r1[x - 1], j) + Dist(j, r3[x + 1]) + Dist(r0[x], g) + Dist(g, r2[x + 2]) + 4 * Dist(f, k);
            if (jg < fk) {
                const unsigned v = jg * 18 < fk * 5 ? DOMINANT : NORMAL;
                if (f != g && f != j) corner[y][x] |= v << (BR * 2);
                if (k != j && k != g) corner[y + 1][x + 1] |= v << (TL * 2);
            } else if (fk < jg) {
                const unsigned v = fk * 18 < jg * 5 ? DOMINANT : NORMAL;
                if (j != f && j != k) corner[y + 1][x] |= v << (TR * 2);
                if (g != f && g != k) corner[y][x + 1] |= v << (BL * 2);
            }
        }
    }
    for (int y = 0; y < B; ++y, out += XBRZ_OUT_STRIDE * 2) {
        for (int x = 0; x < B; ++x) {
            const uint32_t e = px[y + 2][x + 2];
            const unsigned c = corner[y + 2][x + 2];
            uint32_t* const pair0 = (uint32_t*)(out + x * 2);
            uint32_t* const pair1 = (uint32_t*)(out + x * 2 + XBRZ_OUT_STRIDE);
            if (c == 0) {
                const uint32_t v = Pack(e);
                *pair0 = *pair1 = v | v << 16;
                continue;
            }
            const uint32_t *u = &px[y + 1][x + 1], *m = &px[y + 2][x + 1], *d = &px[y + 3][x + 1];
            const uint32_t n[8] = { u[0], u[1], u[2], m[2], d[2], d[1], d[0], m[0] }; /* clockwise from the top left */
            uint32_t o[4] = { e, e, e, e };
            for (int turn = 0; turn < 4; ++turn) {
                const int at = (2 - turn) & 3, before = (at - 1) & 3, after = (at + 1) & 3;
                const unsigned v = (c >> (at * 2)) & 3;
                if (v == NONE)
                    continue;
                const int t = 8 - turn * 2;
                const uint32_t nb = n[(1 + t) & 7], nc = n[(2 + t) & 7], nf = n[(3 + t) & 7], ni = n[(4 + t) & 7],
                               nh = n[(5 + t) & 7], ng = n[(6 + t) & 7], nd = n[(7 + t) & 7];
                bool line = true;
                if (v != DOMINANT) {
                    if (((c >> (before * 2)) & 3) != NONE && Dist(e, ng) >= 30) line = false;
                    else if (((c >> (after * 2)) & 3) != NONE && Dist(e, nc) >= 30) line = false;
                    else if (Dist(e, ni) >= 30 && Dist(ng, nh) < 30 && Dist(nh, ni) < 30 && Dist(ni, nf) < 30 && Dist(nf, nc) < 30)
                        line = false;
                }
                const uint32_t p = Dist(e, nf) <= Dist(e, nh) ? nf : nh;
                if (!line) {
                    o[at] = Mix(p, o[at], 7);
                    continue;
                }
                const int fg = Dist(nf, ng), hc = Dist(nh, nc);
                const bool shallow = fg * 11 <= hc * 5 && e != ng && nd != ng;
                const bool steep = hc * 11 <= fg * 5 && e != nc && nb != nc;
                if (shallow) o[after] = Mix(p, o[after], 8);
                if (steep) o[before] = Mix(p, o[before], 8);
                o[at] = Mix(p, o[at], shallow && steep ? 27 : shallow || steep ? 24 : 16);
            }
            *pair0 = Pack(o[TL]) | (uint32_t)Pack(o[TR]) << 16;
            *pair1 = Pack(o[BL]) | (uint32_t)Pack(o[BR]) << 16;
        }
    }
}

/* Was the block with its surroundings at (bx + dx, by + dy) in the last picture? */
static bool Same(const uint16_t* cur, const uint16_t* old, int bx, int by, int dx, int dy) {
    int x0 = bx - 2, y0 = by - 2, x1 = bx + B + 2, y1 = by + B + 2;
    if (dx == 0 && dy == 0) {
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > W) x1 = W;
        if (y1 > H) y1 = H;
    } else if (x0 < 0 || y0 < 0 || x1 > W || y1 > H || x0 + dx < 0 || y0 + dy < 0 || x1 + dx > W || y1 + dy > H) {
        return false; /* at the edge the filter saw other neighbours */
    }
    const uint16_t* a = cur + y0 * XBRZ_IN_STRIDE + x0;
    const uint16_t* b = old + (y0 + dy) * XBRZ_IN_STRIDE + x0 + dx;
    const int pairs = (x1 - x0) / 2; /* x0 and x1 are even, b may not be */
    for (int y = y0; y < y1; ++y, a += XBRZ_IN_STRIDE, b += XBRZ_IN_STRIDE) {
        const uint32_t* p = (const uint32_t*)a;
        const Unaligned* q = (const Unaligned*)b;
        for (int x = 0; x < pairs; ++x)
            if (p[x] != q[x].v)
                return false;
    }
    return true;
}
/* Does the source of a shifted block lie in finished blocks only? */
static bool Finished(int x, int y) {
    const int x0 = x / B, y0 = y / B, x1 = (x + B - 1) / B, y1 = (y + B - 1) / B;
    return !(sPlain[y0][x0] | sPlain[y0][x1] | sPlain[y1][x0] | sPlain[y1][x1]);
}
static void PlainBlock(const uint16_t* in, int x, int y, uint16_t* out) {
    const uint16_t* r = in + y * XBRZ_IN_STRIDE + x;
    for (int j = 0; j < B; ++j, r += XBRZ_IN_STRIDE, out += XBRZ_OUT_STRIDE * 2) {
        uint32_t *a = (uint32_t*)out, *b = (uint32_t*)(out + XBRZ_OUT_STRIDE);
        for (int i = 0; i < B; ++i)
            a[i] = b[i] = (r[i] | 0x8000u) * 0x10001u;
    }
}
static void CopyBlock(uint16_t* out, const uint16_t* from) {
    for (int y = 0; y < B * 2; ++y, out += XBRZ_OUT_STRIDE, from += XBRZ_OUT_STRIDE) {
        uint32_t* d = (uint32_t*)out;
        const uint32_t* s = (const uint32_t*)from;
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
        d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
    }
}

const uint16_t* Xbrz_Run(int dx, int dy) {
    const unsigned start = sceKernelGetSystemTimeLow();
    const uint16_t* old = sIn[sCurIn];
    sCurIn ^= 1;
    const uint16_t* in = sIn[sCurIn];
    if (dx < -64 || dx > 64 || dy < -64 || dy > 64)
        dx = dy = 0;
    const bool moved = dx != 0 || dy != 0;
    const uint16_t* oldOut = sOut[sCurOut];
    if (moved) /* else the last result is updated in place */
        sCurOut ^= 1;
    uint16_t* out = sOut[sCurOut];
    /* Begin somewhere else each time, so that every block gets its turn. */
    static unsigned first;
    static uint8_t plain[ROWS][COLS];
    first = (first + 211) % (ROWS * COLS);
    bool late = false;
    for (unsigned n = 0, i = first; n < ROWS * COLS; ++n, i = i + 1 == ROWS * COLS ? 0 : i + 1) {
        const int row = (int)i / COLS, col = (int)i % COLS, x = col * B, y = row * B;
        uint16_t* o = out + y * 2 * XBRZ_OUT_STRIDE + x * 2;
        plain[row][col] = 0;
        if (sValid) {
            if (moved && Same(in, old, x, y, dx, dy) && Finished(x + dx, y + dy)) {
                CopyBlock(o, oldOut + (y + dy) * 2 * XBRZ_OUT_STRIDE + (x + dx) * 2);
                continue;
            }
            if (!sPlain[row][col] && Same(in, old, x, y, 0, 0)) {
                if (moved)
                    CopyBlock(o, oldOut + y * 2 * XBRZ_OUT_STRIDE + x * 2);
                continue;
            }
        }
        if (late || (late = sceKernelGetSystemTimeLow() - start > TIME_LIMIT)) {
            PlainBlock(in, x, y, o);
            plain[row][col] = 1;
            continue;
        }
        ++gXbrzFiltered;
        FilterBlock(in, x, y, o);
    }
    gXbrzBlocks += ROWS * COLS;
    memcpy(sPlain, plain, sizeof(sPlain));
    sValid = true;
    gXbrzMicros += sceKernelGetSystemTimeLow() - start;
#ifdef MINISH_TEST
    if (gPspCompare) { /* reused blocks must equal a full calculation */
        static uint16_t check[XBRZ_OUT_STRIDE * B * 2] __attribute__((aligned(4)));
        unsigned bad = 0;
        for (int y = 0; y < H; y += B)
            for (int x = 0; x < W; x += B) {
                if (sPlain[y / B][x / B])
                    continue;
                FilterBlock(in, x, y, check);
                for (int i = 0; i < B * 2; ++i)
                    if (memcmp(check + i * XBRZ_OUT_STRIDE, out + (y * 2 + i) * XBRZ_OUT_STRIDE + x * 2, B * 4)) { ++bad; break; }
            }
        if (bad) Psp_Log("[cmp] xbrz: %u blocks wrong, shift %d %d\n", bad, dx, dy);
    }
#endif
    return out;
}
