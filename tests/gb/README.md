# Game Boy tests

`./run.sh` runs the host tests. `./run.sh folder` also puts pictures there. `./run.sh speed` times it on this Mac.
`peanut_upstream.h` is the untouched emulator (commit in `doom/src/gb/peanut_gb.h`), to compare ours with.

The test games are our own, made by `make_roms.py` with the small assembler in `asm.py`. No game files are kept in the repo: `run.sh` makes them in a temporary folder, `python3 make_roms.py` in `roms/`. All may be sent to the board.
They have no logo, only its first 4 bytes, so a real Game Boy would not start them.

| File | What you should see |
|---|---|
| scroll.gb | Bricks slide left, twice as fast below the middle. The pad moves a ball, one dot a frame. A changes the ball's colors. Bottom row: a dark square for each held button, in the order down up left right start select B A. |
| heavy.gb | The speed test. It never rests: 40 balls, ten to a line, a fast timer and nonstop arithmetic. Watch `gbSpeed()`: `game` should stay at 59 or 60. |
| banks.gb | 1 MB, kind 1. Line 1 counts right answers up to 3E, line 2 stays 00 (wrong answers), line 3 keeps counting. |
| banks5.gb | 128 KB, kind 5. The same, up to 07. |
| save.gb | A number: A adds one, B takes one away. Wait 2 seconds or pause, switch off and on: it must still be there. Line 2 shows 55. |
| save32.gb | The same with all 32 KB of cartridge RAM. Line 2 shows EE if any part was lost. |
| save2.gb | The same on a kind 2 cartridge (512 half bytes). |
| crash.gb | One second of nothing, then "THIS GAME STOPPED". The menu must still work. |
| sleep.gb | A blank screen for ever. Pause and the menu must still work. |
