#!/usr/bin/env python3
"""Makes src/port/rom_tables_data.c: where the engine's constant tables lie in the player's ROM.

The engine was decompiled from the US ROM and expects that ROM's tables. With a US ROM they are copied as they are.
In the European ROM most of them exist too, but moved, so addresses inside them differ. For that ROM the file holds
copy instructions, an address shift map and the remaining differences. It contains no table contents.

Only needed again if the list of tables changes:
  make_rom_tables.py <us tables.json> <european rom.gba> <output.c>
tables.json: [[name, us address, hex bytes], ...]
"""
import json
import struct
import sys
import zlib
from collections import Counter, defaultdict

CHUNK, KEY = 32, 8


def varint(n):
    out = bytearray()
    while n >= 128:
        out.append(n & 127 | 128)
        n >>= 7
    out.append(n)
    return out


def zigzag(n):
    return n * 2 if n >= 0 else -n * 2 - 1


def main():
    tables = [(n, a, bytes.fromhex(h)) for n, a, h in json.load(open(sys.argv[1]))]
    eu = open(sys.argv[2], "rb").read()
    index = defaultdict(list)
    regions = []
    for _, a, d in tables:
        regions.append((max(0, a - 0x3000), a + len(d) + 0x3000))
    seen = bytearray(len(eu))
    for lo, hi in regions:
        for i in range(lo, min(hi, len(eu) - KEY)):
            if not seen[i]:
                seen[i] = 1
                index[eu[i:i + KEY]].append(i)

    def diff(a, b):
        return sum(x != y for x, y in zip(a, b))

    # 1. the best shift for every chunk
    plans = []
    for _, addr, data in tables:
        shifts, last = [], None
        for p in range(0, len(data), CHUNK):
            part = data[p:p + CHUNK]
            cand = Counter()
            for k in range(0, max(1, len(part) - KEY + 1)):
                hits = index.get(part[k:k + KEY], ())
                if len(hits) < 40:
                    for h in hits:
                        s = h - (addr + p + k)
                        if abs(s) <= 0x3000:
                            cand[s] += 1
            options = [s for s, _ in cand.most_common(6)]
            if last is not None:
                options.insert(0, last)
            options = options or [0]
            def cost(s):
                e = addr + p + s
                if e < 0 or e + len(part) > len(eu):
                    return 1e9
                return diff(part, eu[e:e + len(part)]) + (0 if s == last else 3)
            last = min(options, key=cost)
            shifts.append(last)
        plans.append(shifts)

    # 2. how addresses moved, by 256-byte page of the European address
    votes = defaultdict(Counter)
    for (_, addr, data), shifts in zip(tables, plans):
        for c, s in enumerate(shifts):
            if s % 4:
                continue
            for p in range(c * CHUNK, min(len(data), (c + 1) * CHUNK) - 3):
                if (addr + p) % 4:
                    continue
                u, e = struct.unpack_from("<I", data, p)[0], struct.unpack_from("<I", eu, addr + p + s)[0]
                if u >> 24 == 8 and e >> 24 == 8 and abs(u - e) < 0x4000:
                    votes[(e & 0xFFFFFF) >> 8][u - e] += 1
    moves, last = [], None
    for page in sorted(votes):
        d = votes[page].most_common(1)[0][0]
        if d != last:
            moves.append((page << 8, d))
            last = d

    def move(e):
        d = 0
        for start, delta in moves:
            if start > (e & 0xFFFFFF):
                break
            d = delta
        return (e + d) & 0xFFFFFFFF

    # 3. instructions: segments, then the differences that are left
    blob = bytearray()
    for (name, addr, data), shifts in zip(tables, plans):
        segs = []
        for s in shifts:
            if segs and segs[-1][1] == s:
                segs[-1][0] += 1
            else:
                segs.append([1, s])
        blob += varint(len(segs))
        guess, p = bytearray(), 0
        for n, s in segs:
            blob += varint(n) + varint(zigzag(s))
            end = min(len(data), p + n * CHUNK)
            part = bytearray(eu[addr + p + s:addr + end + s])
            if s % 4 == 0:
                for q in range(-(addr + p) % 4, len(part) - 3, 4):
                    v = struct.unpack_from("<I", part, q)[0]
                    if v >> 24 == 8:
                        struct.pack_into("<I", part, q, move(v))
            guess += part
            p = end
        assert len(guess) == len(data), name
        runs, i = [], 0
        while i < len(data):
            if data[i] == guess[i]:
                i += 1
                continue
            j = i + 1
            while j < len(data) and (data[j] != guess[j] or (j + 1 < len(data) and data[j + 1] != guess[j + 1])):
                j += 1
            runs.append((i, j))
            i = j
        blob += varint(len(runs))
        at = 0
        for i, j in runs:
            blob += varint(i - at) + varint(j - i) + bytes((data[k] - guess[k]) & 255 for k in range(i, j))
            at = j
    total = sum(len(d) for _, _, d in tables)
    crc = 0
    for _, _, d in tables:
        crc = zlib.crc32(d, crc)
    with open(sys.argv[3], "w") as f:
        w = f.write
        w("/* Made by tools/scripts/make_rom_tables.py, do not edit.\n"
          " * Places of the engine's constant tables in the ROM; their contents come from the player's ROM. */\n"
          '#include "rom_tables.h"\n\n')
        for n, _, d in tables:
            w(f"u8 {n}[{len(d)}] __attribute__((aligned(4)));\n")
        w(f"\nconst u32 kRomTablesCrc = 0x{crc:08X}u;\nconst u32 kRomTableCount = {len(tables)};\nconst RomTable kRomTables[] = {{\n")
        for n, a, d in tables:
            w(f"    {{ {n}, 0x{a:06X}, {len(d)} }},\n")
        w(f"}};\nconst u32 kRomMoveCount = {len(moves)};\nconst RomMove kRomMoves[] = {{\n")
        for s, d in moves:
            w(f"    {{ 0x{s:06X}, {d} }},\n")
        w(f"}};\nconst u8 kRomTablesEurope[{len(blob)}] = {{\n")
        for i in range(0, len(blob), 24):
            w("    " + ",".join(str(b) for b in blob[i:i + 24]) + ",\n")
        w("};\n")
    print(f"{len(tables)} tables, {total} bytes; instructions {len(blob)} bytes, {len(moves)} address ranges")


main()
