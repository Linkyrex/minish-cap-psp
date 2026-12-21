/* 2x pixel-art scaling after the xBRZ algorithm by Zenju (GPL-3.0,
 * https://sourceforge.net/projects/xbrz/), written for the PSP.
 *
 * Filtering every pixel of every picture is expensive, but most of a picture is
 * the last one, shifted by the scrolling. So pictures and results lie in
 * buffers that wrap around in both directions, at the place their background
 * has in the world: scrolling moves the window over them, not the pixels. A
 * block of 8x8 pixels is filtered again only if it or the 2 pixels around it
 * (all the filter looks at) changed or have just come into view.
 *
 * When the whole picture changes there is not enough time. Blocks past the time
 * limit show plain pixels and are filtered in one of the next pictures. */
#include "psp_sys.h"
#include "xbrz_psp.h"
#include "platform_psp.h"
#include <malloc.h>
#include <math.h>
#include <string.h>

enum { B = 8, S = B + 4, IN_W = XBRZ_IN_STRIDE, IN_H = XBRZ_IN_ROWS, COLS = IN_W / B, ROWS = IN_H / B };
#define FIELDS 0x01F07C1Fu /* r, g, b, five bits each, ten apart */

static uint16_t *sIn[2], *sOut;
static uint8_t *sDist;
static int sCur;
static bool sValid;
static int sX, sY, sW, sH; /* the window: where the picture's top left lies */
static uint8_t sPlain[ROWS][COLS]; /* not filtered yet */
static uint8_t sChanged[ROWS][COLS];
enum { CH_ANY = 1, CH_LEFT = 2, CH_RIGHT = 4, CH_TOP = 8, CH_BOTTOM = 16 }; /* in the 2 pixels at that side */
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
    const unsigned in = IN_W * IN_H * 2, out = in * 4;
    uint8_t* p = memalign(64, in * 2 + out + 0x8000);
    if (!p)
        return false;
    memset(p, 0, in * 2 + out);
    sIn[0] = (uint16_t*)p;
    sIn[1] = (uint16_t*)(p + in);
    sOut = (uint16_t*)(p + in * 2);
    sDist = p + in * 2 + out;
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

uint16_t* Xbrz_Input(void) { return sIn[sCur ^ 1]; }

enum { NONE, NORMAL, DOMINANT };
enum { TL, TR, BR, BL };

/* (bx, by): the block's place in the buffers */
static void FilterBlock(const uint16_t* in, int bx, int by, uint16_t* out) {
    uint32_t px[S][S];
    uint8_t corner[S][S];
    int column[S];
    memset(corner, 0, sizeof(corner));
    /* Outside the picture: its nearest pixel */
    const int wx = (bx - sX) & (IN_W - 1), wy = (by - sY) & (IN_H - 1);
    const int x0 = wx >= IN_W - B ? wx - IN_W : wx, y0 = wy >= IN_H - B ? wy - IN_H : wy;
    for (int x = 0; x < S; ++x) {
        int v = x0 + x - 2;
        v = v < 0 ? 0 : v >= sW ? sW - 1 : v;
        column[x] = (sX + v) & (IN_W - 1);
    }
    for (int y = 0; y < S; ++y) {
        int v = y0 + y - 2;
        v = v < 0 ? 0 : v >= sH ? sH - 1 : v;
        const uint16_t* row = in + ((sY + v) & (IN_H - 1)) * IN_W;
        for (int x = 0; x < S; ++x)
            px[y][x] = Spread(row[column[x]]);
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

static void PlainBlock(const uint16_t* in, int x, int y, uint16_t* out) {
    const uint16_t* r = in + y * IN_W + x;
    for (int j = 0; j < B; ++j, r += IN_W, out += XBRZ_OUT_STRIDE * 2) {
        uint32_t *a = (uint32_t*)out, *b = (uint32_t*)(out + XBRZ_OUT_STRIDE);
        for (int i = 0; i < B; ++i)
            a[i] = b[i] = (r[i] | 0x8000u) * 0x10001u;
    }
}

/* What differs between the last two pictures in a block that is wholly in view */
static unsigned ChangedInside(const uint16_t* cur, const uint16_t* old) {
    const uint32_t *f = (const uint32_t*)cur, *g = (const uint32_t*)old;
    uint32_t any = 0;
    for (int y = 0; y < B; ++y, f += IN_W / 2, g += IN_W / 2)
        any |= (f[0] ^ g[0]) | (f[1] ^ g[1]) | (f[2] ^ g[2]) | (f[3] ^ g[3]);
    if (!any) /* nearly always */
        return 0;
    uint32_t left = 0, middle = 0, right = 0, top = 0, bottom = 0;
    for (int y = 0; y < B; ++y, cur += IN_W, old += IN_W) {
        const uint32_t *p = (const uint32_t*)cur, *q = (const uint32_t*)old;
        const uint32_t l = p[0] ^ q[0], m = (p[1] ^ q[1]) | (p[2] ^ q[2]), r = p[3] ^ q[3];
        left |= l;
        middle |= m;
        right |= r;
        if (y < 2) top |= l | m | r;
        if (y >= B - 2) bottom |= l | m | r;
    }
    return CH_ANY | (left ? CH_LEFT : 0) | (right ? CH_RIGHT : 0) | (top ? CH_TOP : 0) | (bottom ? CH_BOTTOM : 0);
}
/* ... in one at the edge, for its pixels from (x0, y0) to (x1, y1) */
static unsigned ChangedAtEdge(const uint16_t* cur, const uint16_t* old, int x0, int y0, int x1, int y1) {
    unsigned c = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (cur[y * IN_W + x] != old[y * IN_W + x])
                c |= CH_ANY | (x < 2 ? CH_LEFT : 0) | (x >= B - 2 ? CH_RIGHT : 0) | (y < 2 ? CH_TOP : 0) | (y >= B - 2 ? CH_BOTTOM : 0);
    return c;
}

/* Pixels of the new picture that the last one did not show: made different there */
static void NewlySeen(const uint16_t* cur, uint16_t* old, int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; ++y) {
        const int row = ((sY + y) & (IN_H - 1)) * IN_W;
        for (int x = x0; x < x1; ++x) {
            const int at = row + ((sX + x) & (IN_W - 1));
            old[at] = cur[at] ^ 1;
        }
    }
}

const uint16_t* Xbrz_Run(int w, int h, int scrollX, int scrollY, unsigned timeLimit) {
    const unsigned start = sceKernelGetSystemTimeLow();
    uint16_t* old = sIn[sCur];
    sCur ^= 1;
    const uint16_t* in = sIn[sCur];
    scrollX &= IN_W - 1;
    scrollY &= IN_H - 1;
    const int dx = ((scrollX - sX + IN_W / 2) & (IN_W - 1)) - IN_W / 2, dy = ((scrollY - sY + IN_H / 2) & (IN_H - 1)) - IN_H / 2;
    if (w != sW || h != sH || dx < -64 || dx > 64 || dy < -64 || dy > 64)
        sValid = false;
    sX = scrollX;
    sY = scrollY;
    sW = w;
    sH = h;
    if (sValid) {
        if (dx > 0) NewlySeen(in, old, w - dx, 0, w, h);
        if (dx < 0) NewlySeen(in, old, 0, 0, -dx, h);
        if (dy > 0) NewlySeen(in, old, 0, h - dy, w, h);
        if (dy < 0) NewlySeen(in, old, 0, 0, w, -dy);
    }
    /* the blocks the window touches, and where the first begins in the picture (0 or less) */
    const int left = -(sX & (B - 1)), top = -(sY & (B - 1));
    const int cols = (w - left + B - 1) / B, rows = (h - top + B - 1) / B;
    for (int r = 0; r < rows; ++r) {
        const int y = top + r * B, row = ((sY + y) & (IN_H - 1)) / B;
        for (int c = 0; c < cols; ++c) {
            const int x = left + c * B, col = ((sX + x) & (IN_W - 1)) / B;
            const int at = row * B * IN_W + col * B;
            unsigned ch = CH_ANY;
            if (sValid) {
                if (x >= 0 && y >= 0 && x + B <= w && y + B <= h)
                    ch = ChangedInside(in + at, old + at);
                else
                    ch = ChangedAtEdge(in + at, old + at, x < 0 ? -x : 0, y < 0 ? -y : 0, x + B > w ? w - x : B, y + B > h ? h - y : B);
            }
            sChanged[row][col] = ch;
        }
    }
    /* Begin somewhere else each time, so that every block gets its turn. */
    static unsigned first;
    const unsigned all = (unsigned)(rows * cols);
    first = (first + 211) % all;
    bool late = false;
    for (unsigned n = 0, i = first; n < all; ++n, i = i + 1 == all ? 0 : i + 1) {
        const int r = (int)i / cols, c = (int)i % cols;
        const int row = (((sY + top) / B) + r) & (ROWS - 1), col = (((sX + left) / B) + c) & (COLS - 1);
        if (sValid && !sPlain[row][col] && !sChanged[row][col]) {
            const uint8_t *above = sChanged[(row - 1) & (ROWS - 1)], *same = sChanged[row], *below = sChanged[(row + 1) & (ROWS - 1)];
            const int before = (col - 1) & (COLS - 1), after = (col + 1) & (COLS - 1);
            const bool u = r > 0, d = r + 1 < rows, l = c > 0, t = c + 1 < cols;
            if (!((u && (above[col] & CH_BOTTOM)) || (d && (below[col] & CH_TOP)) || (l && (same[before] & CH_RIGHT)) || (t && (same[after] & CH_LEFT))
                  || (u && l && (above[before] & (CH_BOTTOM | CH_RIGHT)) == (CH_BOTTOM | CH_RIGHT))
                  || (u && t && (above[after] & (CH_BOTTOM | CH_LEFT)) == (CH_BOTTOM | CH_LEFT))
                  || (d && l && (below[before] & (CH_TOP | CH_RIGHT)) == (CH_TOP | CH_RIGHT))
                  || (d && t && (below[after] & (CH_TOP | CH_LEFT)) == (CH_TOP | CH_LEFT))))
                continue;
        }
        uint16_t* o = sOut + row * B * 2 * XBRZ_OUT_STRIDE + col * B * 2;
        if (late || (late = sceKernelGetSystemTimeLow() - start > timeLimit)) {
            PlainBlock(in, col * B, row * B, o);
            sPlain[row][col] = 1;
            continue;
        }
        ++gXbrzFiltered;
        FilterBlock(in, col * B, row * B, o);
        sPlain[row][col] = 0;
    }
    gXbrzBlocks += all;
    sValid = true;
    gXbrzMicros += sceKernelGetSystemTimeLow() - start;
#ifdef MINISH_TEST
    if (gPspCompare) { /* blocks that were kept must equal a full calculation; at the edge they keep what they saw of pixels that are gone */
        static uint16_t check[XBRZ_OUT_STRIDE * B * 2] __attribute__((aligned(4)));
        unsigned bad = 0;
        for (int r = 1; r < rows - 1; ++r)
            for (int c = 1; c < cols - 1; ++c) {
                const int row = (((sY + top) / B) + r) & (ROWS - 1), col = (((sX + left) / B) + c) & (COLS - 1);
                const int x = left + c * B, y = top + r * B;
                if (sPlain[row][col] || x < 2 || y < 2 || x + B + 2 > w || y + B + 2 > h)
                    continue;
                FilterBlock(in, col * B, row * B, check);
                for (int i = 0; i < B * 2; ++i)
                    if (memcmp(check + i * XBRZ_OUT_STRIDE, sOut + (row * B * 2 + i) * XBRZ_OUT_STRIDE + col * B * 2, B * 4)) { ++bad; break; }
            }
        if (bad) Psp_Log("[cmp] xbrz: %u blocks wrong, shift %d %d\n", bad, dx, dy);
    }
#endif
    return sOut;
}
