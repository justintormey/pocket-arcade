<p align="center"><img src="docs/hero.png" alt="Pocket Arcade: Doom, Brickfall, Sleigh Run and a Game Boy test game, next to the iPhone controller"></p>

<h1 align="center">Pocket Arcade</h1>

<p align="center"><b>A games console the size of a USB stick. It runs Doom. Your iPhone is the gamepad.</b></p>

<p align="center">
<img alt="Board: ESP32-C6" src="https://img.shields.io/badge/board-ESP32--C6-e7352c">
<img alt="Doom: 32 to 35 fps" src="https://img.shields.io/badge/Doom-32--35_fps-b3271b">
<img alt="PSRAM: none" src="https://img.shields.io/badge/PSRAM-none-6a6ab8">
<img alt="App: iOS 18 or later" src="https://img.shields.io/badge/app-iOS_18%2B-1d3c45">
<a href="LICENSE"><img alt="License: GPL v2 or later" src="https://img.shields.io/badge/license-GPL--2.0--or--later-ffd166"></a>
</p>

It started as "I just got this tiny board, let's build something fun to show my son." It got out of hand.

The board is a [Waveshare ESP32-C6-LCD-1.47](https://www.waveshare.com/wiki/ESP32-C6-LCD-1.47): one 160 MHz RISC-V core, a 1.47-inch screen, one usable button, and **512 KB of RAM with no expansion**. Pocket Arcade turns it into a console with a game menu, its own Wi-Fi network and a proper controller app.

## See it run

<p align="center"><img src="docs/doom.gif" width="640" alt="Doom on the board: picking up armor, fighting soldiers and an imp, and finding the shotgun"></p>
<p align="center"><img src="docs/sleigh-run.gif" width="400" alt="Sleigh Run: Santa's sleigh flies between candy canes, collects presents and crashes on a new record"> <img src="docs/brickfall.gif" width="400" alt="Brickfall: colored pieces drop, fill rows and clear them"></p>

<sub>Doom is its own built-in demo, copied off the real board over USB, which sends about 13 pictures a second; the screen itself shows 32 to 35. Sleigh Run and Brickfall are the same game code the board runs, recorded on a Mac with a script playing.</sub>

## What it plays

| | |
|---|---|
| 🔥 **Doom** | Shareware Doom at 32 to 35 frames a second, filling the 320x172 screen. The levels and monsters are the original ones. |
| 🧱 **Brickfall** | Our own falling-bricks game, with a next piece, a landing shadow and a saved best score. Play it with buttons, or **tilt your iPhone** to steer. |
| 🎅 **Sleigh Run** | The bonus game, for Christmas. One button: fly Santa's sleigh between the candy canes and grab the presents. |
| 🎮 **Game Boy** | Pick a `.gb` file on your phone and it flies over Wi-Fi onto the board. Up to 1 MB, and battery saves are kept. |
| 🕹️ **NES** | Same trick with `.nes` files, on a 6502 and picture unit written from scratch for this chip. Cartridge types 0 to 4, battery saves too. |

The board holds one loaded game at a time and remembers it when the power goes off. The last two games keep their saves.

## The controller

<p align="center"><img src="docs/app.png" width="760" alt="The iPhone app: game list, Doom controls, and a D-pad with A and B for Brickfall"></p>

The app joins the board's Wi-Fi, and the buttons change to suit the game: a stick, Fire, Open and Gun for Doom, a D-pad with A and B for the rest. If the phone goes away, the board lets go of every button within 5 seconds and pauses.

**No iPhone app? No problem.** Join the `PocketArcade` Wi-Fi from a phone with a browser and open `http://192.168.4.1`. The board serves its own gamepad web page. Loading games and tilt need the app.

**No phone at all?** The BOOT button is A (or Fire). Hold it for 4 seconds to get back to the menu.

## How it fits

```mermaid
flowchart LR
  P["iPhone app<br/>buttons, tilt, game files"] -- "WebSocket: buttons" --> B
  W["Any phone's browser"] -- "WebSocket: buttons" --> B
  P -- "HTTP: game file" --> B
  subgraph B["ESP32-C6: 512 KB RAM, 8 MB flash"]
    M["Menu"] --> D["Doom"]
    M --> F["Brickfall"]
    M --> R["Sleigh Run"]
    M --> G["Game Boy"]
    M --> N["NES"]
  end
  B --> S["320x172 screen"]
```

- **Games run straight out of flash.** Doom's 5 MB of data and the loaded cartridge are mapped into memory and read in place. They never get copied to RAM.
- **The NES never holds a whole picture at full size.** Each line is shrunk from 256x240 to 224x172 as it is drawn. The processor's hottest code lives in RAM, and loops that only wait are skipped. In our test with a real game's workload it kept full speed, drew 33 to 35 pictures a second and left 190 KB of RAM free.
- **One game in memory at a time.** Every game plugs into the same small interface, [`doom/src/game.h`](doom/src/game.h): start, frame, pause, stop. Doom isn't good at giving memory back, so starting it a second time quietly restarts the chip, straight back into Doom.
- **The network has to pretend to be a router.** An iPhone joins a Wi-Fi network that offers none, then calls it dead. That one took a while to find.

<details>
<summary><b>What the phone and the board say to each other</b></summary>

Buttons travel as short text messages on `ws://192.168.4.1/ws`:

| Message | Meaning |
|---|---|
| `gdoom` `gbricks` `gsleigh` `ggb` `gmenu` | Start a game, or go to the menu. `ggb` is the loaded game, Game Boy or NES |
| `b<hex>` | Pad buttons held now: 1 A, 2 B, 4 Select, 8 Start, 10 right, 20 left, 40 up, 80 down |
| `m<hex>` | Doom buttons held now: 1 use, 2 fire, 4 and 8 step, 10 to 80 move and turn, 100 menu, 200 map |
| `t<-100..100>`, `tx` | Tilt, or tilt off |
| `p` | Pause |
| `?` | Send me the state |

The board answers with its state as JSON. A game file goes to `POST /rom?name=...`.
</details>

## Build one

You need the board, a Mac and a USB-C cable. The iPhone app also needs Xcode.

**1. Get the tools**

```bash
brew install arduino-cli
arduino-cli core install esp32:esp32@3.3.13 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib install "Adafruit GFX Library@2.0.1" "Adafruit ST7735 and ST7789 Library@1.12.0" "Adafruit BusIO@1.17.4"
```

**2. Flash the board**

```bash
git clone https://github.com/justintormey/pocket-arcade.git
cd pocket-arcade
./flash.sh wad
```

`wad` also downloads the Doom data and writes it to the board, which you only need once. After that, `./flash.sh` is enough, and `./flash.sh build` only compiles. It replaces whatever was on the board. With other ESP32 boards plugged in, it finds the ESP32-C6 by itself; `PORT=/dev/cu.usbmodemXXXX ./flash.sh` picks one by hand.

**3. Put the app on your iPhone**

```bash
brew install xcodegen
cd ios
echo "DEVELOPMENT_TEAM = YOUR_TEAM_ID" > Local.xcconfig
xcodegen
open PocketArcade.xcodeproj
```

Change the bundle identifier in `project.yml` to one of your own, pick your phone in Xcode and press Run. The app uses Apple's Hotspot capability to join the board's Wi-Fi, which needs a paid developer account. Without one, use the web page.

## Get games

**There are no game files in this repo.** Here is where to find them:

| For | Where | Notes |
|---|---|---|
| Doom | [Spritetm/esp32c3-doom-bauble](https://github.com/Spritetm/esp32c3-doom-bauble) | The shareware episode, already converted. `./flash.sh wad` gets it for you and checks it |
| Game Boy | [Libbet and the Magic Floor](https://github.com/pinobatch/libbet/releases) | A free puzzle game with open source code |
| Game Boy | [Homebrew Hub](https://hh.gbdev.io/) | A big library of homebrew games |
| NES | [Thwaite](https://github.com/pinobatch/thwaite-nes/releases) | Defend a small town from missiles. Free, open source code |
| NES | [NES games on itch.io](https://itch.io/games/tag-nes-rom) | New games people still make for the NES |

We haven't tried every game on those pages. Save the file to your iPhone, then tap **Load a game** in the app. If a file can't work, the app says why and keeps the game you had. Only load games you have the right to use.

## What to expect

This is a holiday project at version 0.2.4, not a product.

- **Tested:** all five kinds of game on the real board, driven over USB, plus the test suites below. A real iPhone joins the board's Wi-Fi and connects.
- **Not tested much yet:** long play, tilt and game loading from a real iPhone over Wi-Fi, and the BOOT button during a game. If the app gives up looking for the board, tap **Try again** or reopen it.
- **No sound.** The board has no speaker.
- **No Game Boy Color.** Games that also run on an original Game Boy are fine.
- **The Wi-Fi is open.** Anyone nearby can join it and play or load a game. Your phone has no internet over that network.

## Tests

These run on a Mac, without the board. They make their own little test games.

```bash
tests/board/run.sh    # menu, buttons, uploads and the web page's rules
tests/bricks/run.sh   # Brickfall
tests/sleigh/run.sh   # Sleigh Run
tests/gb/run.sh       # Game Boy
tests/nes/run.sh      # NES
```

`tests/mock/mock_board.py` is a pretend board for working on the app without hardware. `tools/board.py` drives the real one over USB, screenshots included, and `tools/bridge.py` lets the iPhone Simulator play on it.

## Where things are

| Folder | What's in it |
|---|---|
| `doom/` | The firmware: menu, Wi-Fi, game loading, all the games |
| `ios/` | The iPhone app |
| `nes/` | Two NES players we raced against each other. `own` won and is in the firmware |
| `tests/`, `tools/` | Tests, the pretend board and the USB tools |
| `openspec/` | What it should do, written down before it was built |
| [`history.md`](history.md) | Decisions, dead ends and measurements |

## Standing on shoulders

Doom here is a chain of ports: [id Software](https://github.com/id-Software/DOOM) made it, [PrBoom](https://prboom.sourceforge.net/) improved it, [doomhack](https://github.com/doomhack/GBADoom) squeezed it into a Game Boy Advance, and [Sprite_tm](https://github.com/Spritetm/esp32c3-doom-bauble) put it on an ESP32-C3 inside a Christmas bauble. We took it from there to the C6 and this screen. The Game Boy player is [Peanut-GB](https://github.com/deltabeard/Peanut-GB). The menu, Brickfall, Sleigh Run, the NES player, the controller and the app are ours.

Built by [Justin Tormey](https://github.com/justintormey) with Claude Code.

## License

[GPL-2.0-or-later](LICENSE), because the Doom engine is. Parts from other people keep their own licenses, listed in [THIRD_PARTY.md](THIRD_PARTY.md). Doom's art and levels belong to id Software and aren't covered by it. This project isn't connected to id Software, Nintendo, Waveshare or Espressif.
