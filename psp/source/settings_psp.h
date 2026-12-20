#pragma once
#include <stdbool.h>
enum { SCREEN_STRETCHED, SCREEN_3_2, SCREEN_1_1 };
enum { PICTURE_SHARP, PICTURE_SMOOTH, PICTURE_RAW, PICTURE_XBRZ };
enum { OVERLAY_OFF, OVERLAY_LINES, OVERLAY_GRID };

typedef struct PspSettings {
    int colorCorrection, saturation, contrast, brightness;
    int screen, picture, motionBlend, overlay, overlayStrength;
    int volume, showFps, fastForward;
    int holdText, hideHud, autosave, log;
} PspSettings;
extern PspSettings gPsp;

typedef struct PspOption {
    const char* key;         /* settings.ini */
    const char* label;       /* menu; NULL = settings.ini only */
    const char* comment;     /* settings.ini */
    int* value;
    int def, min, max, step;
    const char* const* names; /* NULL = number */
    const char* const* labels;
} PspOption;
extern const PspOption gPspOptions[];
extern const int gPspOptionCount;

void Psp_SaveSettings(void);
/* Call after changing a value: recalculates colours, volume. */
void Psp_ApplySettings(void);
