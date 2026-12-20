/* See tools/scripts/make_rom_tables.py for how the data is made. */
#include "rom_tables.h"
#include <string.h>

static u32 ReadNumber(const u8** p) {
    u32 n = 0, shift = 0;
    while (**p & 128) {
        n |= (u32)(*(*p)++ & 127) << shift;
        shift += 7;
    }
    return n | (u32)*(*p)++ << shift;
}

/* Addresses inside the tables: from the European ROM's layout to the US one's */
static u32 MoveAddress(u32 address) {
    u32 lo = 0, hi = kRomMoveCount;
    while (lo < hi) {
        const u32 mid = (lo + hi) / 2;
        if (kRomMoves[mid].from <= (address & 0xFFFFFF))
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo ? address + (u32)kRomMoves[lo - 1].by : address;
}

static void FillFromEurope(const u8* rom, u32 romSize) {
    const u8* p = kRomTablesEurope;
    for (u32 i = 0; i < kRomTableCount; ++i) {
        const RomTable* t = &kRomTables[i];
        u32 at = 0;
        for (u32 parts = ReadNumber(&p); parts > 0; --parts) {
            const u32 chunks = ReadNumber(&p), z = ReadNumber(&p);
            const s32 shift = (z & 1) ? -(s32)(z / 2) - 1 : (s32)(z / 2);
            const u32 size = chunks * 32 < t->size - at ? chunks * 32 : t->size - at;
            const u32 source = t->address + at + (u32)shift;
            if (source <= romSize && size <= romSize - source)
                memcpy(t->to + at, rom + source, size);
            if (shift % 4 == 0)
                for (u32 q = (0u - (t->address + at)) & 3; q + 4 <= size; q += 4) {
                    u8* w = t->to + at + q;
                    if (w[3] == 8) {
                        const u32 v = MoveAddress(w[0] | (u32)w[1] << 8 | (u32)w[2] << 16 | 8u << 24);
                        w[0] = (u8)v;
                        w[1] = (u8)(v >> 8);
                        w[2] = (u8)(v >> 16);
                        w[3] = (u8)(v >> 24);
                    }
                }
            at += size;
        }
        u8* to = t->to;
        for (u32 runs = ReadNumber(&p); runs > 0; --runs) {
            to += ReadNumber(&p);
            for (u32 n = ReadNumber(&p); n > 0; --n)
                *to++ += *p++;
        }
    }
}

int Port_FillRomTables(const u8* rom, u32 romSize) {
    if (romSize > 0xB0 && rom[0xAF] == 'P') {
        FillFromEurope(rom, romSize);
    } else {
        for (u32 i = 0; i < kRomTableCount; ++i)
            if (kRomTables[i].address + kRomTables[i].size <= romSize)
                memcpy(kRomTables[i].to, rom + kRomTables[i].address, kRomTables[i].size);
    }
    u32 half[16], crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < 16; ++i) {
        half[i] = i;
        for (int k = 0; k < 4; ++k)
            half[i] = half[i] >> 1 ^ ((half[i] & 1) ? 0xEDB88320u : 0);
    }
    for (u32 i = 0; i < kRomTableCount; ++i)
        for (u32 k = 0; k < kRomTables[i].size; ++k) {
            crc ^= kRomTables[i].to[k];
            crc = crc >> 4 ^ half[crc & 15];
            crc = crc >> 4 ^ half[crc & 15];
        }
    return ~crc == kRomTablesCrc;
}
