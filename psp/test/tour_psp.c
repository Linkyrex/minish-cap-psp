/* Test builds only (-DMINISH_TEST=ON): visits every room of the game.
 * autoplay.txt: "tour <first> <step> <ticks per room>"; with "resume", each room is also left and entered again the
 * way a loaded autosave does it, and the player has to be able to walk there. */
#include <stdio.h>
#include "global.h"
#include "save.h"
#include "room.h"
#include "area.h"
#include "main.h"
#include "player.h"
#include "fade.h"
#include "message.h"
#include "entity.h"
#include "port_debug_actions.h"
int Port_DebugAction_AreaIsWarpable(unsigned char area);
extern void Psp_Log(const char* fmt, ...);
extern void Psp_LogFlush(void);
extern void Psp_RequestExit(void);
int gTourFirst = -1, gTourStep = 1, gTourTicks = 160;
static int sIndex = -1, sTimer, sReady, sArea, sRoom, sMissed;
static unsigned sRandom = 12345, sHold;
int gTourResume;
extern bool Psp_AutosavePlace(PlayerRoomStatus* out);
static int sResumed, sFromX, sFromY, sMoved, sWalked, sLastX, sLastY;
static PlayerRoomStatus sPlace;
static void ResumeTick(void) {
    if (sIndex < 0) return;
    if (sTimer == gTourTicks - 60) sWalked = 0;
    else if (sTimer > gTourTicks / 2 && sTimer < gTourTicks - 60 && (gPlayerEntity.base.x.HALF.HI != sLastX || gPlayerEntity.base.y.HALF.HI != sLastY)) sWalked = 1;
    sLastX = gPlayerEntity.base.x.HALF.HI; sLastY = gPlayerEntity.base.y.HALF.HI;
    if (sTimer == gTourTicks / 2) {
        sResumed = Psp_AutosavePlace(&sPlace);
        if (!sResumed) { Psp_Log("[resume] %02x/%02x own place\n", gRoomControls.area, gRoomControls.room); return; }
        gSave.saved_status = sPlace;
        gMain.state = 0; /* GameTask_Transition: what follows after a file was loaded */
        gMain.substate = 0;
        sMoved = 0; sFromX = -9999;
    } else if (sResumed && sTimer < gTourTicks / 2 - 60) {
        const int x = gPlayerEntity.base.x.HALF.HI - gRoomControls.origin_x, y = gPlayerEntity.base.y.HALF.HI - gRoomControls.origin_y;
        if (gRoomControls.area != sPlace.area_next || gRoomControls.room != sPlace.room_next) sMoved = 1; /* walked out */
        if (sFromX == -9999) {
            sFromX = x; sFromY = y;
            Psp_Log("[resume] %02x/%02x: now %02x/%02x, place %d,%d spawn %d, at %d,%d\n", sPlace.area_next, sPlace.room_next,
                    gRoomControls.area, gRoomControls.room, sPlace.start_pos_x, sPlace.start_pos_y, sPlace.spawn_type, x, y);
        }
        if (x != sFromX || y != sFromY) sMoved = 1;
        if (sTimer == 2) { Psp_Log("[resume] %02x/%02x %s\n", sPlace.area_next, sPlace.room_next, sMoved ? "walks" : sWalked ? "STUCK" : "stood still before, too");
            if (!sMoved) Psp_Log("[resume]   at %d,%d action %d.%d flags %08x control %d mobility %d floor %d fade %d message %02x priority %d sub %d frozen %d\n", x, y,
                    gPlayerEntity.base.action, gPlayerEntity.base.subAction, (unsigned)gPlayerState.flags, gPlayerState.controlMode, gPlayerState.mobility,
                    gPlayerState.floor_type, gFadeControl.active, gMessage.state, gPriorityHandler.priority_timer, gMain.substate, gPriorityHandler.event_priority);
            sResumed = 0; }
    }
}
static int FindRoom(int wanted) { /* n-th room of the game */
    int n = 0;
    for (sArea = 0; sArea < 0x90; ++sArea) {
        const RoomHeader* h = gAreaRoomHeaders[sArea];
        if (!h || !Port_DebugAction_AreaIsWarpable((unsigned char)sArea)) continue;
        for (sRoom = 0; sRoom < 64 && h[sRoom].map_x != 0xffff; ++sRoom)
            if (h[sRoom].pixel_width && h[sRoom].pixel_width <= 1024 && h[sRoom].pixel_height && h[sRoom].pixel_height <= 1024 && n++ == wanted) return 1;
    }
    return 0;
}
unsigned Psp_TourTick(void) {
    if (gTourFirst < 0 || gMain.task != TASK_GAME) return 0;
    if (!sReady) {
        if (++sTimer < 200) return 0;
        sReady = 1; sTimer = 0;
        Port_DebugAction_GiveAllItems();
        Port_DebugAction_MaxHearts();
        sIndex = gTourFirst - gTourStep;
    }
    Port_DebugAction_HealFull();
    Port_DebugAction_WarpTick();
    if (gTourResume) ResumeTick();
    if (--sTimer <= 0) {
        if (sIndex >= 0 && (gRoomControls.area != sArea || gRoomControls.room != sRoom))
            Psp_Log("[tour] left or missed %02x/%02x, now %02x/%02x\n", sArea, sRoom, gRoomControls.area, gRoomControls.room);
        if (sMissed == 0) sIndex += gTourStep;
        if (!FindRoom(sIndex)) { Psp_Log("[tour] complete at %d\n", sIndex); Psp_LogFlush(); Psp_RequestExit(); gTourFirst = -1; return 0; }
        const RoomHeader* h = &gAreaRoomHeaders[sArea][sRoom];
        unsigned short x = h->pixel_width / 2, y = h->pixel_height / 2; unsigned char layer = 1;
        Port_DebugAction_WarpSpawnOverride((unsigned char)sArea, (unsigned char)sRoom, &x, &y, &layer);
        const int ok = Port_DebugAction_Warp((unsigned char)sArea, (unsigned char)sRoom, x, y, layer);
        sMissed = ok ? 0 : sMissed + 1;
        if (sMissed > 20) { Psp_Log("[tour] gave up on %02x/%02x\n", sArea, sRoom); sMissed = 0; }
        if (ok) { Psp_Log("[tour] %d room %02x/%02x\n", sIndex, sArea, sRoom); Psp_LogFlush(); }
        sTimer = ok ? gTourTicks : 10;
    }
    if (sTimer > gTourTicks - 60) return 0; /* fade */
    if (sTimer % 12 == 0) {
        static const unsigned b[] = { 0x10, 0x20, 0x40, 0x80, 0x10, 0x20, 0x40, 0x80, 0x4000, 0x2000, 0x200 };
        sRandom = sRandom * 1103515245u + 12345u;
        sHold = b[(sRandom >> 16) % 11] | ((sRandom >> 24) & 1 ? b[(sRandom >> 20) % 11] : 0);
    }
    return sHold;
}

/* Where the player is, at every new room and with every screenshot. */
void Psp_TestPlace(unsigned frame, int now) {
    static int area = -1, room = -1;
    if (gMain.task != TASK_GAME) { area = -1; return; }
    if (!now && (gMain.state != 2 || gMain.substate != 2 || (area == gRoomControls.area && room == gRoomControls.room))) return;
    if (!now) { area = gRoomControls.area; room = gRoomControls.room; }
    Psp_Log("[place] %u: %s %02x/%02x at %d,%d layer %d floor %d | file: %02x/%02x at %d,%d spawn %d\n", frame, now ? "shot" : "room",
            gRoomControls.area, gRoomControls.room, gPlayerEntity.base.x.HALF.HI - gRoomControls.origin_x,
            gPlayerEntity.base.y.HALF.HI - gRoomControls.origin_y, gPlayerEntity.base.collisionLayer, gPlayerState.floor_type,
            gSave.saved_status.area_next, gSave.saved_status.room_next, gSave.saved_status.start_pos_x, gSave.saved_status.start_pos_y,
            gSave.saved_status.spawn_type);
}

/* Steps of a walk. A "go" ends at its place or in a new room, and is given up after 400 frames. */
typedef struct { char kind; int a, b; } Step;
static Step sSteps[256];
static int sStepCount, sStep, sStepTime, sStepArea, sStepRoom;
void Psp_StepAdd(const char* l) {
    Step s = { 0, 0, 0 };
    char kind[8] = "";
    if (sStepCount == 256 || sscanf(l, " %7s", kind) != 1) return;
    s.kind = kind[0];
    if (s.kind == 'h') sscanf(l, " %*s %x %d", (unsigned*)&s.a, &s.b);
    else sscanf(l, " %*s %d %d", &s.a, &s.b);
    sSteps[sStepCount++] = s;
}
unsigned Psp_StepTick(unsigned frame, unsigned* shot) {
    static int settled;
    if (sStep >= sStepCount) return 0;
    if (sStep == 0 && sStepTime == 0) { /* wait for the game */
        settled = gMain.task == TASK_GAME && gMain.state == 2 && gMain.substate == 2 && gPlayerState.controlMode == CONTROL_ENABLED ? settled + 1 : 0;
        if (settled < 60) return 0;
    }
    const Step* s = &sSteps[sStep];
    const int x = gPlayerEntity.base.x.HALF.HI - gRoomControls.origin_x, y = gPlayerEntity.base.y.HALF.HI - gRoomControls.origin_y;
    unsigned b = 0;
    int done = 0;
    if (sStepTime++ == 0) { sStepArea = gRoomControls.area; sStepRoom = gRoomControls.room; }
    switch (s->kind) {
        case 'g':
            if (gMain.substate != 2 || gPlayerState.controlMode != CONTROL_ENABLED) break;
            if (sStepArea != gRoomControls.area || sStepRoom != gRoomControls.room) { done = 1; break; }
            if (x < s->a - 1) b |= 0x20; else if (x > s->a + 1) b |= 0x80;
            if (y < s->b - 1) b |= 0x40; else if (y > s->b + 1) b |= 0x10;
            done = !b;
            if (sStepTime > 400) { Psp_Log("[step] %u: no way to %d,%d, at %d,%d in %02x/%02x\n", frame, s->a, s->b, x, y, gRoomControls.area, gRoomControls.room); done = 1; }
            break;
        case 'h': b = s->a; done = sStepTime >= s->b; break;
        case 'w': done = sStepTime >= s->a; break;
        case 's': *shot = frame; Psp_TestPlace(frame, 1); done = 1; break;
        case 'e': Psp_Log("autoplay end\n"); Psp_RequestExit(); done = 1; break;
    }
    if (done) { ++sStep; sStepTime = 0; }
    return b;
}
