/* The MP2K synth runs in its own thread, which the audio hardware paces. */
#include "psp_sys.h"
#include "port_audio.h"
#include "port_m4a_backend.h"
#include "platform_psp.h"
#include <string.h>

#define RATE 16000
#define FRAMES 512

static int16_t sBuf[2][FRAMES * 2] __attribute__((aligned(64)));
static volatile bool sRun, sPaused;
static SceUID sThread = -1;
extern float Port_Config_GetMasterVolume(void);

static int AudioThread(SceSize a, void* b) {
    (void)a; (void)b;
    Psp_InitThreadFloat();
    int i = 0;
    while (sRun) {
        uint32_t t = sceKernelGetSystemTimeLow();
        if (sPaused)
            memset(sBuf[i], 0, sizeof(sBuf[i]));
        else
            Port_M4A_Backend_Render(sBuf[i], FRAMES, false);
        gPspPerf.audio += sceKernelGetSystemTimeLow() - t;
        sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, sBuf[i]);
        i ^= 1;
    }
    return 0;
}
bool Port_Audio_Init(void) {
    if (!Port_M4A_Backend_Init(RATE))
        return false;
    Port_M4A_Backend_SetMasterVolume(Port_Config_GetMasterVolume());
    if (sceAudioSRCChReserve(FRAMES, RATE, 2) < 0)
        return false;
    sRun = true;
    sThread = sceKernelCreateThread("audio", AudioThread, 0x16, 0x10000, THREAD_ATTR_USER | THREAD_ATTR_VFPU, NULL);
    return sThread >= 0 && sceKernelStartThread(sThread, 0, NULL) >= 0;
}
void Port_Audio_Shutdown(void) {
    if (!sRun)
        return;
    sRun = false;
    SceUInt to = 300000;
    sceKernelWaitThreadEnd(sThread, &to);
    sceAudioSRCChRelease();
    Port_M4A_Backend_Shutdown();
}
void Port_Audio_3DSSetPaused(bool p) { sPaused = p; }
void Port_Audio_Reset(void) { Port_M4A_Backend_Reset(); }
void Port_Audio_SetGbaAccurate(bool a) { (void)a; }
bool Port_Audio_IsGbaAccurate(void) { return true; }
void Port_Audio_SetWidth(float w) { (void)w; }
float Port_Audio_GetWidth(void) { return 1.0f; }
void Port_Audio_SetReverbLevel(int l) { (void)l; }
int Port_Audio_GetReverbLevel(void) { return 0; }
void Port_Audio_SetMasterVolume(float v) { Port_M4A_Backend_SetMasterVolume(v); }
float Port_Audio_GetMasterVolume(void) { return Port_Config_GetMasterVolume(); }
