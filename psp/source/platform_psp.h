#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct PspPerf {
    uint64_t engine, draw, ge, audio, wait;
    uint32_t engineMax, drawMax, ticks, skipped, fallbacks;
} PspPerf;
extern PspPerf gPspPerf;
void Psp_Log(const char* fmt, ...);
/* The current file, now, if autosave is on and the game is in normal play (port_optional_stubs_3ds.c) */
bool Psp_SaveNow(const char* why);
void Psp_LogFlush(void);
/* Test builds: feeds buttons from autoplay.txt and writes screenshots. */
#ifdef MINISH_TEST
void Psp_AutoplayInput(unsigned int* buttons);
void Psp_AutoplayFrame(const void* fb, int width, int height, int stride);
#else
#define Psp_AutoplayInput(buttons) ((void)0)
#define Psp_AutoplayFrame(fb, width, height, stride) ((void)0)
#endif
extern int gPspForceSoftware, gPspCompare;
extern unsigned gPspTicks; /* game ticks since the start */
void Psp_SetLanguage(const char* name);
void Psp_RequestExit(void);
void Psp_InitThreadFloat(void);
