#pragma once
#include <stdbool.h>
/* All draw into the open display list, onto the current 480x272 target. */
void Overlay_Lines(int x0, int y0, int x1, int y1);
void Overlay_Speed(void);
void Menu_Draw(void);
bool Menu_IsOpen(void);
void Menu_Open(void);
void Menu_Input(unsigned buttons);
