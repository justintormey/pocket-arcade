# Design
- Gate: 60 game frames a second in play, at least 20 drawn, 32 KB of heap left with Wi-Fi on. Below that, stop and tell the owner.
- Two candidates are built in `nes/` (outside `doom/`, so the running build is untouched) and measured on the board; the faster correct one moves to `doom/src/nes/`.
- Same `GameApi`, same `rom` partition and upload path; the header picks the emulator. The kind (gb or nes) is kept with the ROM name.
- Licence: must fit with Doom's GPL-2 code (MIT, BSD, zlib, GPL-2 or own code).
- The owner's own game files stay where they are: never copied into the project, app or notes.
