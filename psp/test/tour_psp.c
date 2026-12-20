/* Test builds only (-DMINISH_TEST=ON): visits every room of the game.
 * autoplay.txt: "tour <first> <step> <ticks per room>" */
#include "global.h"
#include "save.h"
#include "room.h"
#include "area.h"
#include "main.h"
#include "player.h"
#include "port_debug_actions.h"
int Port_DebugAction_AreaIsWarpable(unsigned char area);
extern void Psp_Log(const char* fmt, ...);
extern void Psp_LogFlush(void);
extern void Psp_RequestExit(void);
int gTourFirst = -1, gTourStep = 1, gTourTicks = 160;
static int sIndex = -1, sTimer, sReady, sArea, sRoom, sMissed;
static unsigned sRandom = 12345, sHold;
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
