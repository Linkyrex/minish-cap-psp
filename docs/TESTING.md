# Testing

`./build.sh --test` builds `build-test/pbp/EBOOT.PBP`. With an `autoplay.txt` next to it, it plays a script. Numbers
are game ticks (60 per second), buttons are PSP button bits in hex.

```
compare                 check every picture: graphics engine against software renderer, reused xBRZ
                        blocks against a full calculation; differences go to minish.log
1350 8 8                from tick 1350 hold Start (0x8) for 8 ticks
shot 1500               write the screen to shot01500.raw (480x272, 16 bit 5551)
tour 0 8 150            visit every 8th room, starting with the first, 150 ticks each, with random buttons
end 4000                quit
```

`tools/emulator/` has a patch for [PPSSPP](https://github.com/hrydgard/ppsspp) that makes it as strict as a real PSP:
it reports each unaligned access and each floating-point operation that would trap. Build `PPSSPPHeadless` with it and
run with `--cpu=interpreter`; every `STRICT` line in the output is a crash on hardware. Resolve the address with
`psp-addr2line -f -e build-test/minish <pc>`.
