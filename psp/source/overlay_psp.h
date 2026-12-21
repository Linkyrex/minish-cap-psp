#pragma once
#include <stdbool.h>
/* All draw into the open display list, onto the current 480x272 target. */
void Overlay_Lines(int x0, int y0, int x1, int y1);
void Overlay_Speed(void); /* also the "Saved" note after an autosave */
/* A save was written: a note on screen for two seconds, or in the menu that opens now */
void Overlay_Saved(void);
void Menu_Draw(void);
bool Menu_IsOpen(void);
void Menu_Open(void);
void Menu_Input(unsigned buttons);
