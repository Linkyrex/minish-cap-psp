/* Text, the settings menu and the speed display, drawn over the finished picture. */
#include "psp_sys.h"
#include "overlay_psp.h"
#include "settings_psp.h"
#include "platform_psp.h"
#include <pspctrl.h>
#include <stdio.h>
#include <string.h>

extern unsigned char msx[]; /* 8x8 font of the PSP SDK */
static uint16_t sFont[128 * 128] __attribute__((aligned(64)));
static bool sFontReady;
typedef struct { uint16_t u, v; uint32_t color; int16_t x, y, z, pad; } Glyph;
typedef struct { uint32_t color; int16_t x, y, z, pad; } Corner;

static void Begin(void) {
    if (!sFontReady) {
        for (int c = 0; c < 256; ++c)
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                    sFont[((c >> 4) * 8 + y) * 128 + (c & 15) * 8 + x] = (msx[c * 8 + y] & (0x80 >> x)) ? 0xffff : 0;
        sceKernelDcacheWritebackRange(sFont, sizeof(sFont));
        sFontReady = true;
    }
    sceGuSendCommandi(0xD4, 0);
    sceGuSendCommandi(0xD5, (271 << 10) | 479);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}
static void End(void) {
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
}
static void Box(int x0, int y0, int x1, int y1, uint32_t color) {
    Corner* v = sceGuGetMemory(2 * sizeof(Corner));
    v[0] = (Corner){ color, (int16_t)x0, (int16_t)y0, 0, 0 };
    v[1] = (Corner){ color, (int16_t)x1, (int16_t)y1, 0, 0 };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
}
/* 8 wide, h high: 16, or 8 for the font's own size */
static void Glyphs(int x, int y, int h, uint32_t color, const char* s) {
    const int n = (int)strlen(s);
    if (n == 0)
        return;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_ALPHA_TEST);
    sceGuAlphaFunc(GU_GREATER, 0, 0xff);
    sceGuTexMode(GU_PSM_5551, 0, 0, GU_FALSE);
    sceGuTexImage(0, 128, 128, 128, sFont);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    for (int shadow = 1; shadow >= 0; --shadow) {
        Glyph* v = sceGuGetMemory(n * 2 * (int)sizeof(Glyph));
        for (int i = 0; i < n; ++i) {
            const int c = (unsigned char)s[i], u = (c & 15) * 8, w = (c >> 4) * 8, px = x + i * 8 + shadow, py = y + shadow;
            const uint32_t col = shadow ? 0xff000000u : color;
            v[i * 2] = (Glyph){ (uint16_t)u, (uint16_t)w, col, (int16_t)px, (int16_t)py, 0, 0 };
            v[i * 2 + 1] = (Glyph){ (uint16_t)(u + 8), (uint16_t)(w + 8), col, (int16_t)(px + 8), (int16_t)(py + h), 0, 0 };
        }
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, n * 2, 0, v);
    }
}

static void Text(int x, int y, uint32_t color, const char* s) { Glyphs(x, y, 16, color, s); }
/* The menu's text, placed in columns and rows of 8x8 */
static void Print(int column, int row, uint32_t color, const char* s) { Glyphs(column * 8, row * 8, 8, color, s); }

/* Dark lines on every 2nd PSP row (and column): even, whatever the scaling. */
void Overlay_Lines(int x0, int y0, int x1, int y1) {
    if (gPsp.overlay == OVERLAY_OFF)
        return;
    const uint32_t color = (uint32_t)(gPsp.overlayStrength * 255 / 100) << 24;
    const int rows = (y1 - y0) / 2, cols = gPsp.overlay == OVERLAY_GRID ? (x1 - x0) / 2 : 0;
    Begin();
    sceGuDisable(GU_TEXTURE_2D);
    Corner* v = sceGuGetMemory((rows + cols) * 2 * (int)sizeof(Corner));
    for (int i = 0; i < rows; ++i) {
        v[i * 2] = (Corner){ color, (int16_t)x0, (int16_t)(y0 + i * 2 + 1), 0, 0 };
        v[i * 2 + 1] = (Corner){ color, (int16_t)x1, (int16_t)(y0 + i * 2 + 2), 0, 0 };
    }
    for (int i = 0; i < cols; ++i) {
        v[(rows + i) * 2] = (Corner){ color, (int16_t)(x0 + i * 2 + 1), (int16_t)y0, 0, 0 };
        v[(rows + i) * 2 + 1] = (Corner){ color, (int16_t)(x0 + i * 2 + 2), (int16_t)y1, 0, 0 };
    }
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, (rows + cols) * 2, 0, v);
    End();
}

static bool sOpen, sChanged;

static unsigned sSavedAt; /* when the last save was written (0: none) */
static bool sSavedNote; /* the menu was opened with a save */
void Overlay_Saved(void) { sSavedAt = sceKernelGetSystemTimeLow() | 1; }

void Overlay_Speed(void) {
    static unsigned lastTime, ticks, drawn;
    static char text[32];
    ++drawn;
    const unsigned now = sceKernelGetSystemTimeLow();
    if (now - lastTime >= 500000u) {
        const unsigned total = gPspTicks, span = now - lastTime;
        snprintf(text, sizeof(text), "%u%%  %u fps", (unsigned)((total - ticks) * 100ull * 1000000ull / span * 1000 / 59940),
                 (unsigned)((drawn * 1000000ull + span / 2) / span));
        ticks = total;
        drawn = 0;
        lastTime = now;
    }
    if (sOpen)
        return;
    const bool saved = sSavedAt && now - sSavedAt < 2000000u;
    if (!gPsp.showFps && !saved)
        return;
    Begin();
    if (gPsp.showFps)
        Text(6, 252, 0xffffffffu, text);
    if (saved)
        Text(240 - 5 * 4, 252, 0xff90f0ffu, "Saved"); /* (bottom middle: the HUD is in the corners) */
    End();
}

static int sRow, sRepeat;
static unsigned sLast;

/* Bars moving over the whole screen, to tell an effect of the display from one
 * of the game: A moves evenly, B in the uneven steps of the game's scrolling,
 * C like A with less contrast. Same average speed. */
static bool sMotionTest;
static void MotionTest(void) {
    static const uint8_t step[2][4] = { { 2, 3, 2, 3 }, { 2, 2, 2, 4 } };
    static const struct { const char* label; uint32_t back, bar; } band[3] = {
        { "A  even steps", 0xff40c8f0u, 0xff101030u },
        { "B  uneven steps, like the game", 0xff40c8f0u, 0xff101030u },
        { "C  even steps, low contrast", 0xff40a0c0u, 0xff306080u } };
    static unsigned frame, at[2];
    ++frame;
    for (int i = 0; i < 2; ++i) at[i] = (at[i] + step[i][frame & 3]) % 60;
    Begin();
    for (int b = 0; b < 3; ++b) {
        const int y = b * 90, pos = (int)at[b == 1];
        Box(0, y, 480, y + 91, band[b].back);
        for (int x = pos - 60; x < 480; x += 60) {
            Box(x, y + 22, x + 5, y + 84, band[b].bar);
            Box(x + 22, y + 22, x + 24, y + 84, band[b].bar);
            Box(x + 40, y + 36, x + 50, y + 70, band[b].bar);
        }
        Text(8, y + 3, 0xffffffffu, band[b].label);
    }
    Text(330, 3, 0xffffffffu, "Circle = back");
    End();
}

static int Rows(void) { /* options shown in the menu + reset + motion test + close */
    int n = 0;
    while (n < gPspOptionCount && gPspOptions[n].label)
        ++n;
    return n + 3;
}
bool Menu_IsOpen(void) { return sOpen; }
void Menu_Open(void) {
    sOpen = true;
    sChanged = sMotionTest = false;
    sSavedNote = sSavedAt && sceKernelGetSystemTimeLow() - sSavedAt < 500000u;
    sSavedAt = 0; /* (no note in play after the menu) */
    sLast = ~0u;
}
void Menu_Input(unsigned buttons) {
    const unsigned pressed = buttons & ~sLast;
    const int rows = Rows();
    unsigned move = pressed;
    if (buttons & (PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) {
        if (++sRepeat > 20 && sRepeat % 4 == 0)
            move = buttons;
    } else {
        sRepeat = 0;
    }
    sLast = buttons;
    if (sMotionTest) {
        if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS | PSP_CTRL_NOTE | PSP_CTRL_START))
            sMotionTest = false;
        return;
    }
    if (move & PSP_CTRL_UP) sRow = (sRow + rows - 1) % rows;
    if (move & PSP_CTRL_DOWN) sRow = (sRow + 1) % rows;
    int dir = (move & PSP_CTRL_RIGHT) ? 1 : (move & PSP_CTRL_LEFT) ? -1 : 0;
    const bool ok = pressed & PSP_CTRL_CROSS;
    if (sRow < rows - 3) {
        const PspOption* o = &gPspOptions[sRow];
        int v = *o->value;
        if (o->names) {
            if (ok) dir = 1;
            v = (v + dir + o->max + 1) % (o->max + 1);
        } else if (pressed & PSP_CTRL_SQUARE) {
            v = o->def;
        } else {
            v += dir * o->step;
            v = v < o->min ? o->min : v > o->max ? o->max : v;
        }
        if (v != *o->value) {
            *o->value = v;
            sChanged = true;
            Psp_ApplySettings();
        }
    } else if (ok && sRow == rows - 2) {
        sMotionTest = true;
    } else if (ok && sRow == rows - 3) {
        for (int i = 0; i < rows - 3; ++i)
            *gPspOptions[i].value = gPspOptions[i].def;
        sChanged = true;
        Psp_ApplySettings();
    } else if (ok) {
        sOpen = false;
    }
    if (pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_NOTE | PSP_CTRL_START))
        sOpen = false;
    if (!sOpen && sChanged)
        Psp_SaveSettings();
}
void Menu_Draw(void) {
    if (!sOpen)
        return;
    if (sMotionTest) {
        MotionTest();
        return;
    }
    const uint32_t white = 0xffffffffu, gray = 0xffa0a0a0u, yellow = 0xff40e0ffu;
    const int rows = Rows();
    Begin();
    Box(0, 0, 480, 272, 0xe0000000u); /* the game, dimmed almost to black */
    Print(2, 2, yellow, "THE MINISH CAP PSP SETTINGS");
    if (sSavedNote)
        Print(48, 2, white, "Game saved");
    for (int i = 0; i < rows; ++i) {
        const int row = 4 + i + (i == rows - 1); /* (a gap before "Back to the game") */
        const bool on = i == sRow;
        const uint32_t color = on ? white : gray;
        char value[32] = "";
        const char* label = i == rows - 3 ? "Reset all" : i == rows - 2 ? "Motion test" : i == rows - 1 ? "Back to the game" : gPspOptions[i].label;
        if (i < rows - 3) {
            const PspOption* o = &gPspOptions[i];
            if (o->labels) snprintf(value, sizeof(value), "< %s >", o->labels[*o->value]);
            else snprintf(value, sizeof(value), "< %d >", *o->value);
        }
        if (on)
            Print(2, row, white, ">");
        Print(4, row, color, label);
        Print(26, row, color, value);
    }
    Print(2, 30, gray, "Left and Right: change   Circle or the note button: back");
    End();
}
