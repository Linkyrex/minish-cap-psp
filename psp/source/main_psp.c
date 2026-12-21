#include "psp_sys.h"
#include "platform_3ds.h"
#include "psp_sys.h"
#include "platform_psp.h"
#include "settings_psp.h"
#include "port_audio.h"
#include "port_ppu.h"
#include "port_rom.h"
#include "port_runtime_config.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

extern void AgbMain(void);

static int gPspRomIsEurope;

static int FindRom(char* out, size_t size) {
    DIR* dir = opendir(".");
    struct dirent* e;
    int any = 0;
    while (dir && (e = readdir(dir))) {
        size_t n = strlen(e->d_name);
        char code[4];
        if (e->d_name[0] == '.' || n < 5 || strcasecmp(e->d_name + n - 4, ".gba") != 0)
            continue;
        any = 1;
        FILE* f = fopen(e->d_name, "rb");
        if (!f)
            continue;
        int ok = fseek(f, 0xAC, SEEK_SET) == 0 && fread(code, 1, 4, f) == 4 &&
                 (!memcmp(code, "BZMP", 4) || !memcmp(code, "BZME", 4));
        fclose(f);
        if (ok) {
            gPspRomIsEurope = code[3] == 'P';
            snprintf(out, size, "%s", e->d_name);
            closedir(dir);
            return 1;
        }
    }
    if (dir)
        closedir(dir);
    return any ? -1 : 0;
}

/* First start: take over an emulator save lying next to the ROM (<rom>.sav or
 * .srm). Emulators may pad the 8 KB EEPROM image to 128 KB. */
static void ImportSave(const char* rom) {
    const char* own = rom[0] ? (gPspRomIsEurope ? "tmc_eu.sav" : "tmc.sav") : NULL;
    static unsigned char image[8192];
    FILE* f = own ? fopen(own, "rb") : NULL;
    if (!own)
        return;
    if (f) {
        fclose(f);
        return;
    }
    for (int i = 0; i < 2; ++i) {
        char path[264];
        snprintf(path, sizeof(path), "%.*s%s", (int)strlen(rom) - 4, rom, i ? ".srm" : ".sav");
        f = fopen(path, "rb");
        if (!f)
            continue;
        const int ok = fread(image, 1, sizeof(image), f) == sizeof(image);
        fclose(f);
        if (!ok || !(f = fopen(own, "wb")))
            continue;
        fwrite(image, 1, sizeof(image), f);
        fclose(f);
        Psp_Log("imported save %s\n", path);
        return;
    }
}

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    sceIoRemove("minish_old.log"); /* keep the log of the last start, it may end in a crash */
    sceIoRename("minish.log", "minish_old.log");
    Port_Config_Load("settings.ini");
    Platform3DS_Init();
    char rom[256];
    int r = FindRom(rom, sizeof(rom));
    if (r <= 0)
        Platform3DS_ShowFatal(r ? "Unsupported ROM" : "ROM not found",
                              "Put The Minish Cap (Europe) as a .gba file\nnext to this EBOOT.PBP.");
    Psp_Log("Minish Cap PSP v" TMC_PORT_VERSION "\n");
    Psp_Log("rom %s, main stack near %p, free %u KB\n", rom, (void*)rom, (unsigned)(sceKernelTotalFreeMemSize() / 1024));
    ImportSave(rom);
    Port_LoadRom(rom);
    extern int gRomTablesExact;
    Psp_Log("rom tables %s\n", gRomTablesExact ? "ok" : "DIFFER, modified ROM?");
    Psp_Log("rom at %p\n", (void*)gRomData);
    Port_PPU_Init(NULL);
    if (!Port_Audio_Init())
        Psp_Log("audio unavailable\n");
    Psp_ApplySettings();
    Psp_LogFlush();
    AgbMain();
    Psp_SaveNow("quit"); /* HOME: the game loop ends at a frame boundary */
    Port_Audio_Shutdown();
    Port_PPU_Shutdown();
    Psp_Log("closed\n");
    Platform3DS_Shutdown();
    sceKernelExitGame();
    return 0;
}
