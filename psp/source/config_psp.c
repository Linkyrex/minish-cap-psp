/* settings.ini next to the EBOOT. The table below is also the in-game menu. */
#include "port_runtime_config.h"
#include "platform_3ds.h"
#include "platform_psp.h"
#include "settings_psp.h"
#include "port_audio.h"
#include "ppu_ge_psp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PspSettings gPsp;
static char sLanguage[8] = "auto";
static char sPath[64] = "settings.ini";

static const char* const kOnOff[] = { "0", "1", NULL };
static const char* const kOnOffLabel[] = { "Off", "On", NULL };
static const char* const kScreen[] = { "stretched", "3:2", "1:1", NULL };
static const char* const kScreenLabel[] = { "Full screen", "Original 3:2", "Original size", NULL };
static const char* const kPicture[] = { "sharp", "smooth", "raw", "xbrz", NULL };
static const char* const kPictureLabel[] = { "Sharp", "Smooth", "Raw pixels", "xBRZ", NULL };
static const char* const kMotionBlend[] = { "off", "light", "strong", NULL };
static const char* const kMotionBlendLabel[] = { "Off", "Light", "Strong", NULL };
static const char* const kOverlay[] = { "off", "scanlines", "grid", NULL };
static const char* const kOverlayLabel[] = { "Off", "Scanlines", "LCD grid", NULL };
static const char* const kFast[] = { "off", "square", "triangle", NULL };
static const char* const kFastLabel[] = { "Off", "Hold Square", "Hold Triangle", NULL };
static const char* const kAutosave[] = { "off", "1", "5", "10", NULL };
static const char* const kAutosaveLabel[] = { "Off", "Every minute", "Every 5 minutes", "Every 10 minutes", NULL };
static const unsigned kAutosaveMinutes[] = { 0, 1, 5, 10 };

#define NAMED(k, l, c, v, d, n) { k, l, c, &gPsp.v, d, 0, (int)(sizeof(n) / sizeof(n[0])) - 2, 1, n, n##Label }
#define NUMBER(k, l, c, v, d, lo, hi, st) { k, l, c, &gPsp.v, d, lo, hi, st, NULL, NULL }
const PspOption gPspOptions[] = {
    NAMED("color_correction", "Colour correction", "1 = use the three values below, 0 = the game's raw colours", colorCorrection, 1, kOnOff),
    NUMBER("saturation", "Saturation", "Percent of the recommended value, 0 to 200", saturation, 100, 0, 200, 5),
    NUMBER("contrast", "Contrast", "Percent of the recommended value, 50 to 150", contrast, 100, 50, 150, 5),
    NUMBER("brightness", "Brightness", "Percent of the recommended value, 50 to 150", brightness, 100, 50, 150, 5),
    NAMED("screen", "Screen size", "stretched, 3:2 (original shape), 1:1 (original size)", screen, 0, kScreen),
    NAMED("picture", "Filter", "sharp (exact), smooth, raw (nearest pixel), xbrz (smooth edges)", picture, PICTURE_XBRZ, kPicture),
    NAMED("motion_blend", "Motion blend", "off, light, strong: mixes in the previous picture, calmer when moving", motionBlend, 0, kMotionBlend),
    NAMED("overlay", "Overlay", "off, scanlines, grid", overlay, OVERLAY_LINES, kOverlay),
    NUMBER("overlay_strength", "Overlay strength", "Percent", overlayStrength, 30, 5, 80, 5),
    NUMBER("volume", "Volume", "0 to 100", volume, 100, 0, 100, 5),
    NAMED("fast_forward", "Fast-forward", "Button to hold: off, square, triangle", fastForward, 0, kFast),
    NAMED("autosave", "Autosave", "off, 1, 5, 10: minutes between saves of the current file; it is also saved when this menu opens and when the game is quit", autosave, 2, kAutosave),
    NAMED("show_fps", "Show speed", "1 = show game speed and drawn pictures per second", showFps, 0, kOnOff),
    NAMED("hold_to_advance_text", NULL, "1 = text runs on while A or B is held", holdText, 0, kOnOff),
    NAMED("hide_hud", NULL, "1 = hide hearts, rupees and buttons", hideHud, 0, kOnOff),
    NAMED("log", NULL, "1 = write speed measurements to minish.log", log, 0, kOnOff),
};
const int gPspOptionCount = sizeof(gPspOptions) / sizeof(gPspOptions[0]);

void Psp_SaveSettings(void) {
    FILE* f = fopen(sPath, "wb");
    if (!f)
        return;
    fprintf(f, "# The Minish Cap PSP\r\n"
               "# Language of a new save (European ROM): auto (like the PSP), en, de, fr, es, it.\r\n"
               "# Existing saves keep theirs; change it with the language entry in the file menu.\r\nlanguage=%s\r\n",
            sLanguage);
    for (int i = 0; i < gPspOptionCount; ++i) {
        const PspOption* o = &gPspOptions[i];
        fprintf(f, "# %s\r\n", o->comment);
        if (o->names)
            fprintf(f, "%s=%s\r\n", o->key, o->names[*o->value]);
        else
            fprintf(f, "%s=%d\r\n", o->key, *o->value);
    }
    fclose(f);
}

void Port_Config_Load(const char* path) {
    char line[160], key[64], value[64];
    snprintf(sPath, sizeof(sPath), "%s", path);
    for (int i = 0; i < gPspOptionCount; ++i)
        *gPspOptions[i].value = gPspOptions[i].def;
    FILE* f = fopen(path, "rb");
    if (!f) {
        Psp_SaveSettings();
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || sscanf(line, " %63[^= ] = %63s", key, value) != 2)
            continue;
        if (!strcmp(key, "language")) {
            snprintf(sLanguage, sizeof(sLanguage), "%s", value);
            Psp_SetLanguage(value);
        }
        for (int i = 0; i < gPspOptionCount; ++i) {
            const PspOption* o = &gPspOptions[i];
            if (strcmp(key, o->key))
                continue;
            if (o->names) {
                for (int n = 0; o->names[n]; ++n)
                    if (!strcmp(value, o->names[n]))
                        *o->value = n;
            } else {
                const int v = atoi(value);
                *o->value = v < o->min ? o->min : v > o->max ? o->max : v;
            }
        }
    }
    fclose(f);
}

void Psp_ApplySettings(void) {
    /* 100 % in the menu: tuned by eye on a PSP-3000 */
    Ge_SetColors(gPsp.colorCorrection, (float)gPsp.saturation * 0.0095f, (float)gPsp.contrast * 0.0105f,
                 (float)gPsp.brightness * 0.0080f);
    Port_Audio_SetMasterVolume((float)gPsp.volume / 100.0f);
}

float Port_Config_GetMasterVolume(void) { return (float)gPsp.volume / 100.0f; }
bool Port_Config_GetHoldToAdvanceText(void) { return gPsp.holdText; }
bool Port_Config_GetHideTopHud(void) { return gPsp.hideHud; }
bool Port_Config_AutosaveEnabled(void) { return gPsp.autosave != 0; }
u32 Port_Config_AutosaveIntervalMs(void) { return kAutosaveMinutes[gPsp.autosave & 3] * 60000u; }

/* Fixed on the PSP */
u32 Port_Config_TargetFps(void) { return 60; }
void Port_Config_CycleTargetFps(int direction) { (void)direction; }
bool Port_Config_PortSettingsMenuEnabled(void) { return false; }
int Port_Config_PreferredRegion(void) { return -1; }
void Port_Config_SetActiveSaveProfile(const char* path) { (void)path; }
bool Port_Config_GetLeftStick(float* x, float* y) {
    Platform3DS_ReadCircle(x, y);
    return false;
}
float Port_Config_GetAnalogDeadzone(void) { return 0.3f; }
bool Port_Config_InputPressed(PortInput input) {
    return (unsigned)input < 10 && ((~Platform3DS_ReadKeyInput() >> input) & 1);
}
bool Port_Config_InputEdgePressed(PortInput input) {
    return (unsigned)input < 10 && ((Platform3DS_ReadKeyDownInput() >> input) & 1);
}
bool Port_Config_SoftSlotPressed(int slot) { (void)slot; return false; }
