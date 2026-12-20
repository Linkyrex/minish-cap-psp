/* Kernel module: only kernel code can see the music-note button. Copies the pad
 * state to the game until the game says stop, or its main thread is gone. */
#include <pspkernel.h>
#include <pspctrl.h>
#include "buttons.h"

PSP_MODULE_INFO("MinishButtons", PSP_MODULE_KERNEL, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

static SharedButtons* sShared;
static SceUID sGameThread, sThread = -1;
static volatile int sStop;

static int Copy(SceSize args, void* argp) {
    (void)args; (void)argp;
    while (!sStop) {
        SceKernelThreadInfo info;
        SceCtrlData pad;
        info.size = sizeof(info);
        /* The game's memory is only safe to touch while the game lives. */
        if (sceKernelReferThreadStatus(sGameThread, &info) < 0 || !sShared->run)
            break;
        sceCtrlPeekBufferPositive(&pad, 1);
        sShared->buttons = pad.Buttons;
        sceKernelDelayThread(8000);
    }
    sceKernelExitDeleteThread(0);
    return 0;
}

int module_start(SceSize args, void* argp) {
    if (args != sizeof(SharedButtons*))
        return 1;
    sShared = *(SharedButtons**)argp;
    sGameThread = sShared->gameThread;
    sThread = sceKernelCreateThread("MinishButtons", Copy, 0x18, 0x800, 0, NULL);
    if (sThread < 0)
        return 1;
    sceKernelStartThread(sThread, 0, NULL);
    return 0;
}

int module_stop(SceSize args, void* argp) {
    (void)args; (void)argp;
    SceUInt timeout = 200000;
    sStop = 1;
    if (sThread >= 0)
        sceKernelWaitThreadEnd(sThread, &timeout);
    return 0;
}
