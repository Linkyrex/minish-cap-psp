#pragma once
/* The engine's constant tables. They are not part of this repository: they are
 * filled from the player's ROM when the game starts. */
#include "port_types.h"

typedef struct { u8* to; u32 address, size; } RomTable;
typedef struct { u32 from; s32 by; } RomMove;
extern const RomTable kRomTables[];
extern const u32 kRomTableCount, kRomMoveCount, kRomTablesCrc;
extern const RomMove kRomMoves[];
extern const u8 kRomTablesEurope[];

/* Returns 1 if the result is exactly what the engine was built for. */
int Port_FillRomTables(const u8* rom, u32 romSize);
