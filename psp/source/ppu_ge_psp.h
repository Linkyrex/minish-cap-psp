#pragma once
#include <stdbool.h>
extern int virtuappu_mode1_obj_clip_enable;
extern const char* gGeFallbackReason;
void Ge_Init(void);
/* 1.0 = unchanged */
void Ge_SetColors(int on, float saturation, float contrast, float brightness);
/* Every GBA colour (BGR555) as shown; NULL = unchanged */
extern const unsigned short* gPspColorTable;
/* Adds the GBA picture to the open display list; false = needs the software renderer. */
bool Ge_RenderGba(void* target, int stride);
