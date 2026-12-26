# NES player, our own code

Plays NES files with cartridge types 0 to 4 on the ESP32-C6 board, without sound. Written from public descriptions of the machine; no other emulator's code is in it.

## How it works
- `src/nes/cpu.h` the 6502. Time is counted in picture dots, 3 to a CPU cycle. A loop that only waits is skipped to the next event, with the same result as running it.
- `src/nes/ppu.h` the picture, one line at a time, reduced from 256x240 to 224x172 as it is made. No full-size frame is kept.
- `src/nes/nes.cpp` cartridges, registers, the frame, and the game interface (`nesApi`).
- `src/nes/machine.h` all state, in one allocation, and `NES_HOT`, which puts code in RAM on the board.
- The CPU runs a whole line at once; the picture unit then draws that line. A skipped frame does everything but draw.

## Limits
- No sound. This copy does not keep battery saves; the one in the firmware (`doom/src/nes`) does.
- Changes a game makes in the middle of a line show from the next line on. At most 4 sets of colors in one picture.
- Mapper 4's line counter ticks once a line while the picture is on; it does not follow the real address line.
- Only the common unofficial instructions are exact. PAL games run at the NTSC speed.

## Tests
`test/run.sh` makes the test games in `test/roms/` and runs everything. `test/play.cpp` saves pictures of any game. `bench/build.sh` builds the speed test for the board.

Our test games: `light` text, two sprites, and the buttons as a number (A is 80, B 40, SELECT 20, START 10, up 8, down 4, left 2, right 1). `heavy` never rests: 64 sprites and 14 line interrupts a frame. `scroll-v`, `scroll-h` a still top bar, the rest slides over both screens. `mapper1` to `mapper4` read every bank and show how many were right and how many wrong.
