# Other people's work in this repo

Our own code is GPL-2.0-or-later. See [LICENSE](LICENSE).

| Where | What | License |
|---|---|---|
| `doom/src/engine/` | The Doom engine: id Software, then PrBoom, then [GBADoom](https://github.com/doomhack/GBADoom) by doomhack, then [esp32c3-doom-bauble](https://github.com/Spritetm/esp32c3-doom-bauble) by Sprite_tm, commit `b7a005313dc0a1fa20b334efd4237a9fd7780413`. Changed here for the ESP32-C6 | GPL-2.0-or-later, as the notices in the files say |
| `doom/src/gb/peanut_gb.h`, `tests/gb/peanut_upstream.h` | [Peanut-GB](https://github.com/deltabeard/Peanut-GB) by Mahyar Koshkouei, commit `d0bcca771c83a2638c93a9ae61f3d51f226dc905`, with parts of [SameBoy](https://github.com/LIJI32/SameBoy) by Lior Halphon. The first is changed, the second is not | MIT, notice in the files |
| `nes/ported/` | Nofrendo by Matthew Conte, from [retro-go](https://github.com/ducalex/retro-go), commit `4ced120669750ca7228fd0414211430c1d923166`. Cut down and changed. Not part of the firmware | GNU Library GPL v2, and GPL v2 for the component: [COPYING](nes/ported/COPYING) |
| `nes/ported/tests/ref/agnes.*` | [agnes](https://github.com/kgabis/agnes) by Krzysztof Gabis, unchanged. Only used to check our results | MIT, notice in the file |

A few small engine files carry no notice of their own: `config.h`, `doom_iwad.h`, `gba_functions.h`, `global_data.c`, `global_data.h`, `global_init.h`, `m_cheat.c`, `m_cheat.h`, `m_recip.c`, `m_recip.h`, `st_gfx.c` and `st_gfx.h`. They came with the ports above, which are based on GPL code. Some maths in `gba_functions.h` is from [jaguardoom](https://github.com/Arc0re/jaguardoom).

## Not in this repo

- **Doom's data.** `doom1gba.wad` (the shareware episode) and `stbar.h` (the status bar art) belong to id Software. `flash.sh` downloads them from Sprite_tm's repo and checks them.
- **Game Boy and NES games.** None are included. The test games are our own and are made by the test scripts.

The pictures in `docs/` show Doom running, to show what the project does. Doom's art belongs to id Software.
