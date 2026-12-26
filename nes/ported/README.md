# NES core, ported candidate

nofrendo's NES core, cut down for the ESP32-C6: 160 MHz, no FPU, no PSRAM. `nesApi` in `nes.h` is a game for the arcade.

## Where it comes from

Source: https://github.com/ducalex/retro-go, `retro-core/components/nofrendo`, commit
`4ced120669750ca7228fd0414211430c1d923166`. Files used: `nes/cpu.c`, `ppu.c`, `nes.c`, `mem.c`, `input.c`, `apu.c`,
`mappers/map000-004.c`, and one palette from `palettes.h`.
Licence: the files say GNU Library GPL version 2, the component's `COPYING` says GPL version 2. The Library GPL lets
its code be used under the GPL, so this fits a GPL-2 app. The author's legend must stay in the files.

| Looked at | Licence | Why, or why not |
|---|---|---|
| retro-go's nofrendo | GPL-2 / LGPL-2 | Taken: draws by line, 8-bit pixels, reads the ROM in place, maintained |
| espressif/esp32-nesemu `693e378` | none stated for the repo | Same core, but the 2017 version, without later fixes |
| InfoNES | Apache-2.0 | Does not fit GPL-2 |
| agnes `0e4220b` | MIT | Works dot by dot, so slow; no mapper 3. Used here to check our core |

What changed: `cpu.cpp` keeps nofrendo's instruction macros, with cached code fetch, level interrupts and skipped
waiting loops. `ppu.cpp` and `mapper.cpp` are largely rewritten. There is no sound; only its counters run.

## Tests

`tests/run.sh [picture folder]` runs everything with address and undefined-behaviour checks. `tests/run.sh speed` times
it on this computer. `tests/run.sh play <game> <folder> <script>` plays a file where it lies. The games in the tests are
our own, made by `make_roms.py`. `tests/ref/agnes.*` is agnes, unchanged; it is not part of the app.

## Speed on the board

`bench/build.sh <build folder>` builds, and with a serial port as second word also flashes. It replaces the app, but
leaves the Doom data, the saves and the stored game. It prints microseconds a frame, drawn and not drawn, and the heap
used. 60.1 frames a second leaves 16639 us for a frame.

In the app: put the `.cpp` and `.h` files in `doom/src/nes/`, and define `NES_IN_RAM` for them, or the hot code stays in flash.

## Known faults

- Changes in the middle of a line (scroll, picture banks) show from the next line on.
- The MMC3 line counter ticks once a drawn line at a fixed place, not from the picture address as on the real chip.
- MMC1 does not ignore the second of two writes in a row. Mappers 2 and 3 have no bus conflicts.
- Colour emphasis is ignored. Sample playback does not slow the CPU. Sound counters move once a line.
- One pad only.
- START plus SELECT pauses, but the first of the two still reaches the game.
- 256 x 240 becomes 224 x 172: 11 lines are cut off, and rows and columns are merged. Text on rows with no gap touches.
