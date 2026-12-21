#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Both buffers wrap around: pixel (x, y) of a picture scrolled by (sx, sy) lies
 * at ((x + sx) % 512, (y + sy) % 256), its four results at twice that. */
enum { XBRZ_IN_STRIDE = 512, XBRZ_IN_ROWS = 256, XBRZ_OUT_STRIDE = 1024, XBRZ_OUT_ROWS = 512 };
bool Xbrz_Init(void);
/* Where the graphics chip puts the next picture (5551). */
uint16_t *Xbrz_Input(void);
/* Filters it to twice the size. Returns the result, 5551. */
const uint16_t *Xbrz_Run(int w, int h, int scrollX, int scrollY, unsigned timeLimit);
extern unsigned gXbrzBlocks, gXbrzFiltered, gXbrzMicros;
