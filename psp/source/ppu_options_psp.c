#include "port_ppu.h"
#include "port_runtime_config.h"
void Port_PPU_SetWindowTitle(const char* title) {
    (void)title;
}
void Port_PPU_ToggleFullscreen(void) {
}
bool Port_PPU_IsFullscreen(void) {
    return true;
}
void Port_PPU_CycleWindowScale(int direction) {
    (void)direction;
}
unsigned char Port_PPU_WindowScale(void) {
    return 1;
}
void Port_PPU_ApplyWindowScale(void) {
}
void Port_PPU_ToggleSmoothing(void) {
}
void Port_PPU_CyclePresentationMode(int direction) {
    (void)direction;
}
const char* Port_PPU_PresentationModeName(void) {
    return "Stretched";
}
void Port_PPU_CycleFilter(int direction) {
    (void)direction;
}
const char* Port_PPU_FilterName(void) {
    return "Off";
}
void Port_PPU_SetVSync(bool enabled) {
    (void)enabled;
}
bool Port_PPU_VSyncEnabled(void) {
    return true;
}
unsigned Port_PPU_DisplayRefreshRate(void) {
    return 60;
}
void Port_PPU_SetColorCorrection(bool e) { (void)e; }
bool Port_PPU_ColorCorrectionEnabled(void) { return false; }
void Port_PPU_SetPersistence(bool enabled, float rho) {
    (void)enabled;
    (void)rho;
}
void Port_OpenInGameSettingsModal(void) {
}
bool Port_InGameSettingsModalIsOpen(void) {
    return false;
}
