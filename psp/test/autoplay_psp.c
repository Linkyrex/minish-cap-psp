/* Automated tests (test builds also take "> go x y", "> hold <hex buttons> <frames>", "> wait <frames>", "> shot",
 * "> end": one after the other, once a file is played): with autoplay.txt next to the EBOOT, feeds buttons and
 * writes screenshots. Lines: "<frame> <frames> <hex buttons>" or "shot <frame>"
 * or "end <frame>". */
#include "platform_psp.h"
#include "platform_3ds.h"
#include "settings_psp.h"
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>
typedef struct { unsigned at, len, buttons; } Ev;
static Ev sEv[512];
static int sCount = -1;
static unsigned sFrame, sShotPending;
#ifdef MINISH_TEST
extern void Psp_TestPlace(unsigned frame, int now);
extern void Psp_StepAdd(const char* line);
extern unsigned Psp_StepTick(unsigned frame, unsigned* shot);
extern int gTourResume, gTourFirst, gTourStep, gTourTicks;
extern unsigned Psp_TourTick(void);
#endif
static void Load(void) {
    sCount = 0;
    FILE* f = fopen("autoplay.txt", "r");
    char l[80];
    if (!f) return;
    gPsp.log = 1;
    while (sCount < 512 && fgets(l, sizeof(l), f)) {
        Ev e = { 0, 0, 0 };
        if (!strncmp(l, "software", 8)) { gPspForceSoftware = 1; continue; }
        if (!strncmp(l, "compare", 7)) { gPspCompare = 1; continue; }
#ifdef MINISH_TEST
        if (l[0] == '>') { Psp_StepAdd(l + 1); continue; }
        if (!strncmp(l, "resume", 6)) { gTourResume = 1; continue; }
        if (sscanf(l, "tour %d %d %d", &gTourFirst, &gTourStep, &gTourTicks) == 3) continue;
#endif
        if (sscanf(l, "shot %u", &e.at) == 1) e.buttons = 0xFFFFFFFF;
        else if (sscanf(l, "end %u", &e.at) == 1) e.buttons = 0xFFFFFFFE;
        else if (sscanf(l, "%u %u %x", &e.at, &e.len, &e.buttons) != 3) continue;
        sEv[sCount++] = e;
    }
    fclose(f);
}
void Psp_AutoplayInput(unsigned int* buttons) {
    if (sCount < 0) Load();
    if (sCount == 0) return;
    ++sFrame;
#ifdef MINISH_TEST
    *buttons |= Psp_TourTick();
    Psp_TestPlace(sFrame, 0);
    *buttons |= Psp_StepTick(sFrame, &sShotPending);
#endif
    for (int i = 0; i < sCount; ++i) {
        if (sEv[i].buttons == 0xFFFFFFFF) { if (sEv[i].at == sFrame) {
                sShotPending = sFrame;
#ifdef MINISH_TEST
                Psp_TestPlace(sFrame, 1);
#endif
            } }
        else if (sEv[i].buttons == 0xFFFFFFFE) { if (sEv[i].at == sFrame) { Psp_Log("autoplay end\n"); Psp_RequestExit(); } }
        else if (sFrame >= sEv[i].at && sFrame < sEv[i].at + sEv[i].len) *buttons |= sEv[i].buttons;
    }
}
void Psp_AutoplayFrame(const void* fb, int w, int h, int stride) {
    if (!sShotPending) return;
    char n[32];
    snprintf(n, sizeof(n), "shot%05u.raw", sShotPending);
    sShotPending = 0;
    SceUID f = sceIoOpen(n, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    for (int y = 0; y < h; ++y) sceIoWrite(f, (const uint16_t*)fb + y * stride, w * 2);
    sceIoClose(f);
    /* Writing took time the game should not try to catch up. */
    Platform3DS_MarkFrameDiscontinuity(OLD3DS_FRAME_PACER_DISCONTINUITY_DUMP);
}
