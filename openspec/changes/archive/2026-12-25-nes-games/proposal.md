## Why
The owner wants to play an NES file on the board. Approved 2026-12-25: test speed first, then build loading and play only if it is fast enough.

## What Changes
- [J] Speed test of an NES emulator on the real board. This is the gate for everything below
- [J] Load a `.nes` file from the phone's Files app and play it
- [C] Only simple cartridge types at first (0, 1, 2, 3, 4 where they fit)

Out of scope: sound, two people playing, SNES, more than one loaded game at a time.

## Impact
Starts after `pocket-arcade` works. One loaded game still fits: an NES game replaces a Game Boy game and the other way round.
