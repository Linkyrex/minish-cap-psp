#include "port_audio_mute.h"
#include "platform_3ds.h"
#include "platform_psp.h"
#include "overlay_psp.h"
#include "port_reborn.h"
#include "port_runtime_config.h"
#include "port_tts.h"
#include "main.h"
#include "save.h"
#include "area.h"
#include "asm.h"
#include "fade.h"
#include "flags.h"
#include "game.h"
#include "message.h"
#include "player.h"
#include "room.h"

#include <stdbool.h>
#include <stdint.h>

bool Port_Reborn_IsEnabled(RebornFeature feature) {
    (void)feature;
    return false;
}
void Port_Reborn_SetEnabled(RebornFeature feature, bool enabled) {
    (void)feature;
    (void)enabled;
}
unsigned Port_Reborn_GetMask(void) {
    return 0;
}
void Port_Reborn_ApplyMask(unsigned mask) {
    (void)mask;
}
void Port_Reborn_NotifyJustResumed(void) {
}
bool Port_Reborn_ConsumeJustResumed(void) {
    return false;
}

void Port_TTS_Speak(const char* text, const PortTtsOptions* options) {
    (void)text;
    (void)options;
}
void Port_TTS_Stop(void) {
}
bool Port_TTS_GetEnabled(void) {
    return false;
}

bool Port_AudioMute_ShouldSuppress(unsigned int soundRequest) {
    (void)soundRequest;
    return false;
}
int Port_Debug_NoclipEnabled(void) {
    return 0;
}

static uint64_t sNextAutosaveMs;

/* Where a loaded autosave starts. The game itself notes the place only on the way into an area with a name of its own
 * (Hyrule Field, a dungeon); in a house or a cave the file keeps the place before that. An autosave starts at the spot
 * where the player came into the current room instead: from there the room, which is set up again on loading, can
 * always be played. */
static PlayerRoomStatus sEntry;
static bool sEntryKnown;
static u8 sEntryArea, sEntryRoom;

/* These keep the game's own place: carts and barrel are put back on loading, the player hangs on a beanstalk, or a
 * fight or an escape is under way. */
static bool KeepsOwnPlace(u32 area) {
    switch (area) {
        case AREA_BEANSTALKS:
        case AREA_EZLO_CUTSCENE:
        case AREA_SIMONS_SIMULATION:
        case AREA_DEEPWOOD_SHRINE:
        case AREA_DEEPWOOD_SHRINE_BOSS:
        case AREA_CAVE_OF_FLAMES:
        case AREA_CAVE_OF_FLAMES_BOSS:
        case AREA_FORTRESS_OF_WINDS_TOP:
        case AREA_INNER_MAZAAL:
        case AREA_PALACE_OF_WINDS_BOSS:
        case AREA_DARK_HYRULE_CASTLE:
        case AREA_DARK_HYRULE_CASTLE_OUTSIDE:
        case AREA_VAATIS_ARMS:
        case AREA_VAATI_3:
        case AREA_VAATI_2:
        case AREA_DARK_HYRULE_CASTLE_BRIDGE:
            return true;
    }
    return CheckGlobalFlag(ENDING);
}

/* The player stands on plain ground and can walk. */
static bool StandsSafely(void) {
    const Entity* p = &gPlayerEntity.base;
    const u32 busy = PL_BUSY | PL_DROWNING | PL_CAPTURED | PL_USE_PORTAL | PL_HIDDEN | PL_FALLING | PL_FROZEN |
                     PL_IN_MINECART | PL_FLAGS10000 | PL_GYORG_FIGHT | PL_ROLLING | PL_MOLDWORM_CAPTURED | PL_IN_HOLE |
                     PL_PARACHUTE | PL_ENTER_MINECART | PL_USE_OCARINA | PL_CLIMBING;
    const bool minish = (gPlayerState.flags & PL_MINISH) != 0;
    if (gMain.task != TASK_GAME || gMain.state != GAMETASK_MAIN || gMain.substate != GAMEMAIN_UPDATE ||
        gFadeControl.active || gRoomControls.reload_flags != 0 || (gMessage.state & MESSAGE_ACTIVE))
        return false;
    if (p->action != (minish ? PLAYER_MINISH : PLAYER_NORMAL) || p->z.WORD != 0 || p->health == 0 ||
        (gPlayerState.flags & busy) || gPlayerState.controlMode != CONTROL_ENABLED || gPlayerState.jump_status ||
        gPlayerState.swim_state || GetCollisionDataAtEntity((struct Entity_*)p) != 0) /* (not in a wall or furniture) */
        return false;
    switch (gPlayerState.floor_type) {
        case SURFACE_NORMAL:
        case SURFACE_SHALLOW_WATER:
        case SURFACE_SLOPE_GNDGND_V:
        case SURFACE_SLOPE_GNDGND_H:
        case SURFACE_LIGHT_GRADE:
        case SURFACE_29:
            return true;
    }
    return false;
}

static void TrackEntry(void) {
    if (gMain.task != TASK_GAME || gMain.state != GAMETASK_MAIN || sEntryArea != gRoomControls.area ||
        sEntryRoom != gRoomControls.room) {
        sEntryKnown = false;
        sEntryArea = gRoomControls.area;
        sEntryRoom = gRoomControls.room;
    }
    if (sEntryKnown || !StandsSafely())
        return;
    const Entity* p = &gPlayerEntity.base;
    sEntry.area_next = sEntryArea;
    sEntry.room_next = sEntryRoom;
    sEntry.start_anim = p->animationState;
    sEntry.spawn_type = (gPlayerState.flags & PL_MINISH) ? PL_SPAWN_MINISH : PL_SPAWN_DEFAULT;
    sEntry.start_pos_x = p->x.HALF.HI - gRoomControls.origin_x;
    sEntry.start_pos_y = p->y.HALF.HI - gRoomControls.origin_y;
    sEntry.layer = p->collisionLayer;
    sEntryKnown = true;
}

/* The place for an autosave in *out; false: the game's own. */
bool Psp_AutosavePlace(PlayerRoomStatus* out) {
    if (!sEntryKnown || sEntryArea != gRoomControls.area || sEntryRoom != gRoomControls.room ||
        KeepsOwnPlace(sEntryArea))
        return false;
    *out = gRoomTransition.player_status; /* (with the places on the maps) */
    out->area_next = sEntry.area_next;
    out->room_next = sEntry.room_next;
    out->start_anim = sEntry.start_anim;
    out->spawn_type = sEntry.spawn_type;
    out->start_pos_x = sEntry.start_pos_x;
    out->start_pos_y = sEntry.start_pos_y;
    out->layer = sEntry.layer;
    return true;
}

extern u32 WriteSaveFile(u32 index, SaveFile* saveFile);
extern bool Port_Config_AutosaveEnabled(void);
extern u32 Port_Config_AutosaveIntervalMs(void);

int Port_QuickSave_AutoEnabled(void) {
    return Port_Config_AutosaveEnabled() ? 1 : 0;
}
void Port_QuickSave_SetAutoEnabled(int enabled) {
    sNextAutosaveMs = enabled ? Platform3DS_Milliseconds() + Port_Config_AutosaveIntervalMs() : 0;
}

/* The desktop port's autosave is a full machine-state snapshot, which is
 * intentionally not used on 3DS because its native pointers are not safely
 * relocatable. The device implementation writes the game's ordinary active
 * save slot instead, through the same checksum and atomic EEPROM path as the
 * pause menu. It runs on the game thread and only at a normal gameplay frame
 * boundary. */
/* The current file, now, if the game is in normal play. Returns whether it was written. */
bool Psp_SaveNow(const char* why) {
    if (!Port_Config_AutosaveEnabled() || gMain.task != TASK_GAME || gMain.pauseFrames != 0 ||
        gSaveHeader->signature != SIGNATURE || gSaveHeader->saveFileId >= NUM_SAVE_SLOTS)
        return false;
    UpdateGlobalProgress();
    const PlayerRoomStatus own = gSave.saved_status; /* the game's Save goes on with its own place */
    Psp_AutosavePlace(&gSave.saved_status);
    const bool ok = WriteSaveFile(gSaveHeader->saveFileId, &gSave) != 0;
    Psp_Log("[save] %s: file %u %s, in %02x/%02x, starts in %02x/%02x at %d,%d\n", why,
            (unsigned)gSaveHeader->saveFileId, ok ? "written" : "FAILED", gRoomControls.area, gRoomControls.room,
            gSave.saved_status.area_next, gSave.saved_status.room_next, gSave.saved_status.start_pos_x,
            gSave.saved_status.start_pos_y);
    gSave.saved_status = own;
    if (ok)
        Overlay_Saved();
    sNextAutosaveMs = Platform3DS_Milliseconds() + Port_Config_AutosaveIntervalMs();
    return ok;
}

void Port_QuickSave_AutoTick(void) {
    TrackEntry();
    if (!Port_Config_AutosaveEnabled()) {
        sNextAutosaveMs = 0;
        return;
    }
    uint64_t now = Platform3DS_Milliseconds();
    if (sNextAutosaveMs == 0 || (int64_t)(sNextAutosaveMs - now) > (int64_t)Port_Config_AutosaveIntervalMs()) { /* (also when the interval got shorter) */
        sNextAutosaveMs = now + Port_Config_AutosaveIntervalMs();
        return;
    }
    if ((int64_t)(now - sNextAutosaveMs) < 0)
        return;
    if (!Psp_SaveNow("autosave"))
        sNextAutosaveMs = now + 1000; /* not in normal play: try again in a second */
}
