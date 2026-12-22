/* PSP implementation of the Platform3DS_* interface the shared code calls.
 *
 * Address rule: GBA cartridge addresses are 0x08000000..0x08FFFFFF and the
 * engine tells them from native pointers by value. PSP user memory starts at
 * 0x08800000, so the executable is linked at 0x09000000 and the heap and
 * stacks lie above it. Only platform buffers may use the 8 MB below. */
#include "platform_3ds.h"
#include "platform_psp.h"
#include "settings_psp.h"
#include "overlay_psp.h"
#include "xbrz_psp.h"
#include "port_hdma.h"
#include "../buttons/buttons.h"

#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspfpu.h>
#include <psppower.h>
#include <psprtc.h>
#include <psputility.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>

PSP_MODULE_INFO("MinishCapPSP", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
PSP_MAIN_THREAD_PRIORITY(0x20);
PSP_HEAP_SIZE_KB(-1536);

static volatile bool sRunning = true;
static SceCtrlData sPad;
static uint32_t sPadPrev, sPadDown;
static unsigned sNextVcount;
static bool sClockValid;
static unsigned sSkips;
PspPerf gPspPerf;
unsigned gPspTicks;
static uint64_t sBoundaryStart, sBoundaryEnd;

static char sLogBuf[4096];
static int sLogLen;

void Psp_RequestExit(void) { sRunning = false; }

void Psp_LogFlush(void) {
    if (!gPsp.log)
        sLogLen = 0;
    if (sLogLen == 0)
        return;
    SceUID f = sceIoOpen("minish.log", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (f >= 0) {
        sceIoWrite(f, sLogBuf, sLogLen);
        sceIoClose(f);
    }
    sLogLen = 0;
}

void Psp_Log(const char* fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    if (n >= (int)sizeof(line))
        n = sizeof(line) - 1;
    sceIoWrite(1, line, n);
    if (sLogLen + n > (int)sizeof(sLogBuf))
        Psp_LogFlush();
    memcpy(sLogBuf + sLogLen, line, n);
    sLogLen += n;
}

static int ExitCallback(int a, int b, void* c) {
    (void)a; (void)b; (void)c;
    sRunning = false;
    return 0;
}
static int CallbackThread(SceSize args, void* argp) {
    (void)args; (void)argp;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", ExitCallback, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

/* PSP threads start with float traps on: a single 0/0 or denormal kills the
 * program. The game relies on the usual quiet results. Call in every thread. */
void Psp_InitThreadFloat(void) {
    pspFpuSetEnable(0);
    pspFpuSetFS(1);
}

/* The music-note button, through the kernel module buttons.prx. Without the
 * module everything else works; the menu then opens with L + R + Select. */
static SharedButtons sShared;
static SceUID sButtonModule = -1;
static void StartButtons(void) {
    SharedButtons* arg = &sShared;
    int status = 0;
    sShared.run = 1;
    sShared.gameThread = sceKernelGetThreadId();
    sButtonModule = sceKernelLoadModule("buttons.prx", 0, NULL);
    const int r = sButtonModule < 0 ? sButtonModule : sceKernelStartModule(sButtonModule, sizeof(arg), &arg, &status, NULL);
    Psp_Log("buttons.prx: %08x\n", (unsigned)r);
}
static void StopButtons(void) {
    int status = 0;
    sShared.run = 0;
    if (sButtonModule < 0)
        return;
    if (sceKernelStopModule(sButtonModule, 0, NULL, &status, NULL) >= 0)
        sceKernelUnloadModule(sButtonModule);
    sButtonModule = -1;
}

int Platform3DS_Init(void) {
    Psp_InitThreadFloat();
    scePowerSetClockFrequency(333, 333, 166);
    StartButtons();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    SceUID t = sceKernelCreateThread("callbacks", CallbackThread, 0x11, 0x1000, 0, NULL);
    if (t >= 0)
        sceKernelStartThread(t, 0, NULL);
    return 1;
}
void Platform3DS_Shutdown(void) {
    StopButtons();
    Psp_LogFlush();
}
bool Platform3DS_IsRunning(void) { return sRunning; }
bool Platform3DS_IsNew3DS(void) { return false; }
bool Platform3DS_CanUseCore1(void) { return false; }
unsigned Platform3DS_Core1TimeLimit(void) { return 0; }

static bool sMenuWanted;
static unsigned sSwallow, sRawButtons;

static bool NubActive(int* x, int* y) {
    *x = (int)sPad.Lx - 128;
    *y = (int)sPad.Ly - 128;
    return *x * *x + *y * *y > 48 * 48;
}

static bool sNoteAlone; /* the music note pressed with nothing else */
static bool sNoteTap;   /* ... and let go again quickly: opens and closes the menu */
#define NOTE_TAP_US 400000u /* held longer it is the PSP's own mute */

static void PollInput(void) {
    sPadPrev = sPad.Buttons;
    sceCtrlPeekBufferPositive(&sPad, 1);
    sPad.Buttons |= sShared.buttons & PSP_CTRL_NOTE;
    Psp_AutoplayInput(&sPad.Buttons);
    /* Music note alone, on release: plugins use it together with other buttons, and holding it mutes the PSP. */
    static bool note;
    static unsigned noteSince;
    sNoteTap = false;
    const unsigned others = sPad.Buttons & 0xffff & ~(unsigned)PSP_CTRL_NOTE;
    const unsigned combo = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT;
    if (sPad.Buttons & PSP_CTRL_NOTE) {
        if (!note) {
            sNoteAlone = true;
            noteSince = sceKernelGetSystemTimeLow();
        }
        if (others)
            sNoteAlone = false;
        note = true;
    } else if (note) {
        note = false;
        sNoteTap = sNoteAlone && sceKernelGetSystemTimeLow() - noteSince < NOTE_TAP_US;
        sMenuWanted |= sNoteTap;
    }
    if ((sPad.Buttons & combo) == combo && (sPadPrev & combo) != combo)
        sMenuWanted = true;
    /* Buttons still held when the menu closes do not reach the game. */
    sSwallow &= sPad.Buttons;
    sRawButtons = sPad.Buttons;
    sPad.Buttons &= ~sSwallow;
    sPadDown = sPad.Buttons & ~sPadPrev;
}

static uint16_t ToGba(uint32_t b) {
    uint16_t k = 0;
    if (b & PSP_CTRL_CROSS) k |= 1;
    if (b & PSP_CTRL_CIRCLE) k |= 2;
    if (b & PSP_CTRL_SELECT) k |= 4;
    if (b & PSP_CTRL_START) k |= 8;
    if (b & PSP_CTRL_RIGHT) k |= 16;
    if (b & PSP_CTRL_LEFT) k |= 32;
    if (b & PSP_CTRL_UP) k |= 64;
    if (b & PSP_CTRL_DOWN) k |= 128;
    if (b & PSP_CTRL_RTRIGGER) k |= 256;
    if (b & PSP_CTRL_LTRIGGER) k |= 512;
    return k;
}
uint16_t Platform3DS_ReadKeyInput(void) {
    uint16_t k = ToGba(sPad.Buttons);
    int x, y;
    if (NubActive(&x, &y)) {
        int ax = abs(x), ay = abs(y);
        if (ax * 5 > ay * 2) k |= x > 0 ? 16 : 32;
        if (ay * 5 > ax * 2) k |= y > 0 ? 128 : 64;
    }
    if ((k & 48) == 48) k &= ~48;
    if ((k & 192) == 192) k &= ~192;
    return (uint16_t)(~k & 0x3ff);
}
uint16_t Platform3DS_ReadKeyDownInput(void) { return ToGba(sPadDown); }
uint32_t Platform3DS_KeysHeld(void) { return sPad.Buttons; }
void Platform3DS_ReadCircle(float* x, float* y) { if (x) *x = 0; if (y) *y = 0; }

uint64_t Platform3DS_SystemTick(void) { return (uint64_t)sceKernelGetSystemTimeWide(); }
uint64_t Platform3DS_TicksPerSecond(void) { return 1000000u; }
uint64_t Platform3DS_Milliseconds(void) { return Platform3DS_SystemTick() / 1000u; }

int Platform3DS_IsNativeAddress(uintptr_t v) { return v >= 0x09000000u && v < 0x0C000000u; }
int Platform3DS_IsActiveStackAddress(uintptr_t v) { return Platform3DS_IsNativeAddress(v); }

/* ROM: last thing the heap must hold in one piece. */
void* linearAlloc(size_t size) { return memalign(64, size); }
void linearFree(void* p) { free(p); }

void Platform3DS_MarkFrameDiscontinuity(Old3DSFramePacerDiscontinuity r) { (void)r; sClockValid = false; }

static bool TurboHeld(void) {
    return (gPsp.fastForward == 1 && (sPad.Buttons & PSP_CTRL_SQUARE)) ||
           (gPsp.fastForward == 2 && (sPad.Buttons & PSP_CTRL_TRIANGLE));
}

/* One engine tick per vblank. A late tick skips drawing (at most twice in a
 * row) so the game keeps its speed. */
bool Platform3DS_BeginFrameBoundary(void) {
    sBoundaryStart = Platform3DS_SystemTick();
    if (sBoundaryEnd) {
        uint64_t d = sBoundaryStart - sBoundaryEnd;
        gPspPerf.engine += d;
        if (d > gPspPerf.engineMax) gPspPerf.engineMax = (uint32_t)d;
    }
    ++gPspPerf.ticks;
    ++gPspTicks;
    if (TurboHeld() && !sMenuWanted) { /* 3 ticks per picture */
        static unsigned turbo;
        sClockValid = false;
        if (++turbo % 3)
            return false;
    }
    const unsigned now = sceDisplayGetVcount();
    if (!sClockValid || (int)(now - sNextVcount) > 8) {
        sNextVcount = now;
        sClockValid = true;
    }
    ++sNextVcount;
    const int late = (int)(now - sNextVcount) + 1; /* 0 = on time */
    if (late >= 1 && sSkips < 2) {
        ++sSkips;
        ++gPspPerf.skipped;
        return false;
    }
    sSkips = 0;
    return true;
}
void Platform3DS_WaitForVBlank(void) {
    uint64_t t = Platform3DS_SystemTick();
    while ((int)(sceDisplayGetVcount() - sNextVcount) < 0)
        sceDisplayWaitVblankStart();
    gPspPerf.wait += Platform3DS_SystemTick() - t;
    PollInput();
    if (sMenuWanted) {
        /* The game stands still; its last picture is drawn again with the new settings. */
        extern void Port_PPU_PresentFrame(void);
        sMenuWanted = false;
        Psp_SaveNow("menu");
        Menu_Open();
        do {
            Port_PPU_PresentFrame();
            port_hdma_vblank_reset();
            sceDisplayWaitVblankStart();
            PollInput();
            Menu_Input((sRawButtons & ~(unsigned)PSP_CTRL_NOTE) | (sNoteTap ? PSP_CTRL_NOTE : 0));
        } while (Menu_IsOpen() && sRunning);
        sMenuWanted = false;
        sSwallow = sRawButtons;
        sNoteAlone = false; /* letting go of the note that closed the menu does not open it again */
        sPad.Buttons = 0;
        sClockValid = false;
    }
}
void Platform3DS_PumpWithoutVBlank(void) { PollInput(); }
void Platform3DS_EndFrameBoundary(void) {
    sBoundaryEnd = Platform3DS_SystemTick();
    if (gPspPerf.ticks >= 600) {
        PspPerf p = gPspPerf;
        static uint64_t last;
        uint64_t span = sBoundaryEnd - last;
        last = sBoundaryEnd;
        Psp_Log("[perf] %u.%02u ticks/s, drawn %u/%u | engine %u us (max %u) draw %u us (max %u) ge %u us software %u audio %u us/tick wait %u "
                "us | free %u KB\n",
                (unsigned)(600000000ull / span), (unsigned)(60000000000ull / span % 100), p.ticks - p.skipped, p.ticks,
                (unsigned)(p.engine / p.ticks), p.engineMax, (unsigned)(p.draw / (p.ticks - p.skipped + 1)), p.drawMax, (unsigned)(p.ge / (p.ticks - p.skipped + 1)), p.fallbacks,
                (unsigned)(p.audio / p.ticks), (unsigned)(p.wait / p.ticks), (unsigned)(sceKernelTotalFreeMemSize() / 1024));
        if (gXbrzBlocks) {
            const unsigned pictures = gXbrzBlocks / 600;
            Psp_Log("[xbrz] %u us/picture, %u of 600 blocks filtered\n", gXbrzMicros / pictures, gXbrzFiltered / pictures);
            gXbrzBlocks = gXbrzFiltered = gXbrzMicros = 0;
        }
        memset(&gPspPerf, 0, sizeof(gPspPerf));
        Psp_LogFlush();
        sBoundaryEnd = Platform3DS_SystemTick();
        sClockValid = false;
    }
}
bool Platform3DS_TurboHeld(void) { return false; }
unsigned Platform3DS_TurboMultiplier(void) { return 1; }
void Platform3DS_SetTurboMultiplier(unsigned m) { (void)m; }
void Platform3DS_SetStage(uint32_t s) { (void)s; }
void Platform3DS_Heartbeat(void) {}
void Platform3DS_WatchdogPoll(void) {}
void Platform3DS_RequestQuickDump(void) {}

void Platform3DS_ShowFatal(const char* title, const char* message) {
    gPsp.log = 1;
    Psp_Log("[fatal] %s: %s\n", title ? title : "", message ? message : "");
    Psp_LogFlush();
    pspDebugScreenInit();
    pspDebugScreenPrintf("%s\n\n%s\n\nHOME = quit\n", title ? title : "Error", message ? message : "");
    while (sRunning)
        sceKernelDelayThread(100000);
    sceKernelExitGame();
}
void Platform3DS_Debug(const char* m) { if (m) Psp_Log("%s", m); }
void Arm11FastMemcpy(void* d, const void* s, size_t n) { memcpy(d, s, n); }
void Arm11FastMemset(void* d, int v, size_t n) { memset(d, v, n); }

bool Port_SecondScreen_3DS_UpdateOpen(void) { return false; }
void Port_SecondScreenState_Publish(void) {}
/* 64-bit counters in statistics only; one CPU, so masking interrupts is enough. */
uint64_t __atomic_fetch_add_8(volatile void* p, uint64_t v, int order) {
    (void)order;
    unsigned s = sceKernelCpuSuspendIntr();
    uint64_t old = *(volatile uint64_t*)p;
    *(volatile uint64_t*)p = old + v;
    sceKernelCpuResumeIntr(s);
    return old;
}

/* Save-header language slots of the European ROM: English 2, French 3, German 4, Spanish 5, Italian 6. */
static int sLanguage = -1;
void Psp_SetLanguage(const char* name) {
    static const char* const names[] = { "en", "fr", "de", "es", "it" };
    sLanguage = -1;
    for (int i = 0; i < 5; ++i)
        if (strncmp(name, names[i], 2) == 0)
            sLanguage = 2 + i;
}
unsigned char Psp_DefaultLanguageSlot(void) {
    if (sLanguage > 0)
        return (unsigned char)sLanguage;
    int v = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &v);
    switch (v) {
        case PSP_SYSTEMPARAM_LANGUAGE_FRENCH: return 3;
        case PSP_SYSTEMPARAM_LANGUAGE_GERMAN: return 4;
        case PSP_SYSTEMPARAM_LANGUAGE_SPANISH: return 5;
        case PSP_SYSTEMPARAM_LANGUAGE_ITALIAN: return 6;
        default: return 2;
    }
}
