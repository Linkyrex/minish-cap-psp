#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { XBRZ_IN_STRIDE = 256, XBRZ_OUT_STRIDE = 512 };
bool Xbrz_Init(void);
/* Where the graphics engine puts the next 240x160 picture (5551). */
uint16_t* Xbrz_Input(void);
/* Filters that picture to 480x320. (dx, dy): how far the background scrolled
 * since the last call. Returns the result, 5551. */
const uint16_t* Xbrz_Run(int dx, int dy);
extern unsigned gXbrzBlocks, gXbrzFiltered, gXbrzMicros;
