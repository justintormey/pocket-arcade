# Pocket Arcade (doom-c6) - Project History

## Project Overview
A pocket game machine on a Waveshare ESP32-C6-LCD-1.47 (non-touch, 172x320 screen, 8 MB flash, no PSRAM). Its menu has Doom, Brickfall (falling bricks), Sleigh Run (one-button Christmas game) and one loaded Game Boy or NES game. An iPhone app is the controller over the board's own Wi-Fi ("PocketArcade"); the board's web page is a second controller.

## Key Context & Decisions
- **What it must do:** `openspec/specs/`. **How the parts talk** (game interface, messages, flash layout, saves): `design.md` in the archived pocket-arcade change.
- **Doom engine:** Sprite_tm's ESP32-C3 port, https://github.com/Spritetm/esp32c3-doom-bauble at b7a0053, itself from doomhack's GBADoom, from PrBoom. GPL v2; some Sprite_tm files are beer-ware. Keep the notices. `doom/src/engine/` is the adapted copy.
- **Built with the Arduino core, not ESP-IDF:** it was already installed, and ESP-IDF needs several GB more.
- **Flash:** app 0x10000, saves 0x220000, Doom data 0x230000 (written once with `./flash.sh wad`), loaded game 0x700000 (1 MB). Doom data moved from 0x310000 in 0.2.0.
- **RAM:** Doom takes whatever is free at start minus 32 KB for Wi-Fi (`KEEP_FREE`, z_zone.c). A second Doom start restarts the board.
- **NES core is our own** (`doom/src/nes/`), cartridge types 0 to 4, no sound. `nes/` holds the two candidates that were compared; nothing uses that folder.
- **The file checks exist twice on purpose:** `header.h` on the board and `ios/App/GameFile.swift` on the phone, same rules and same words. Change both, with a test on each side.
- **Game files are never part of the project or the app.** `flash.sh` gets the Doom data and status bar art from the pinned upstream commit and checks them; the tests make their own games.
- **No sound:** the board has no speaker.
- **Sleigh Run** came from the separate `sleigh-run` project (its own firmware for this board) and was refitted to `game.h`; this copy is the one to change.
- **README pictures:** Doom comes off the board with `tools/board.py`; Sleigh Run and Brickfall come from the test builds of the game code. Never publish a picture that shows a commercial game or its name.
- **Upstream bug fixed:** `dest=color` in `V_DrawPatchNoScale` left the status bar without numbers or face.

## Current Status
✅ Active: v0.2.4 (2026-12-26): board flashed, and app v0.2.4 is on the iPhone. **The app connected from the real phone** at 21:06:47 on 2026-12-25 (phone=1, web_opens=1, ws_opens=1), about 6 s after joining. Before 0.2.3 the board offered no router by DHCP: the phone joined and got 192.168.4.2, but iOS kept every connection waiting with "Network is down" (path unsatisfied). Keep the router on; no captive portal or catch-all DNS. Only seconds of the connection were seen before the USB cable came out, so staying connected and mobile data while joined are not checked. Known weak spot: while the phone is already on the Wi-Fi, the app can use up its two join tries (iOS error 13), and then it won't rejoin until Try again or a restart of the app.
- On the board, driven over USB: menu, Brickfall, Sleigh Run (34 fps), Doom (32-35 fps), Game Boy and NES games, uploads, refusals, pause when the phone goes quiet, loaded game kept across a restart.
- A commercial NES game (kept outside the project): full speed (61 game frames/s, 33-35 pictures/s), 190 KB RAM free; about 1 s to load over USB.
- App 0.2.4: 18 logic tests and the 10 screen tests on the pretend board pass. The 5 on the real board through the USB bridge last passed before 0.2.4 (they replace the loaded game).

## Unfinished Work
1. First real-phone check: joining the Wi-Fi, playing, tilt, loading a file, lost connection, and whether the phone keeps its mobile data while joined.
2. Never tried: the BOOT button during play and pulling the power during a save.

## Known limits
- One loaded game at a time. The last two games keep their saves.
- NES games that switch between several banks of cartridge memory (a few type 1 strategy and RPG games) are refused when the file says so. Old files often don't say so; those would start and then corrupt their own save.
- Pulling the power during a larger save may mix old and new parts of it.
- In Doom, Gun shares its message value with Open + Step right.
- Many fast restarts in a row can jam the Mac's USB link; replug the board.

## Important Notes
- **No touch or motion chip** (scanned 2026-12-25: no I2C device answers on GPIO 0-5, 18-20, 23; the touch version uses 18/19). Tilt comes from the phone.
- **iPhone USB-C can only power this board, not carry data:** iPhone apps can't open a plain USB serial device, and the C6's USB can't act as anything else.
- Tilt works in the app only: browsers need https for motion sensors.
- `tools/board.py` drives the board over USB (messages, uploads, pictures, fps); it needs the port to itself. `tools/bridge.py` lets the app in the simulator play on the real board over USB.

## Technical Details
- Board: `./flash.sh` build and flash, `./flash.sh wad` also writes the Doom data, `./flash.sh build` compiles only. The port comes from `tools/port.py` (also used by `tools/board.py`): the port whose firmware answers like Pocket Arcade, else the one ESP32-C6, so another ESP32 on USB (the eReader S3) is never flashed by mistake; `PORT=/dev/cu.x` picks one by hand. Before 2026-12-30 both took the first `/dev/cu.usbmodem*`.
- App: `ios/`, xcodegen (`project.yml`), scheme PocketArcade, bundle com.justintormey.pocketarcade. Install: in `ios/`, `xcodebuild build -project PocketArcade.xcodeproj -scheme PocketArcade -destination 'generic/platform=iOS' -derivedDataPath build/device -allowProvisioningUpdates`, then `xcrun devicectl device install app --device <UDID> build/device/Build/Products/Debug-iphoneos/PocketArcade.app`. The Mac's screen must be unlocked, or signing fails with "No Accounts".
- Connection trouble: `python3 tools/board.py i` shows joins, ip, web_opens and ws_opens (first messages). The app's side: `xcrun devicectl device copy from --device <UDID> --domain-type appDataContainer --domain-identifier com.justintormey.pocketarcade --source Library/Caches/connection.log --destination <file>`.
- Tests: `tests/{board,bricks,sleigh,gb,nes,port}/run.sh` on the Mac; `ios` Tests and UITests in the simulator (UITests need `tests/mock/mock_board.py`, and `tools/bridge.py` with the board for RealBoardTests).
- BOOT button: plays without a phone (A, or fire in Doom), held 4 s goes to the menu.
- Public repo: https://github.com/justintormey/pocket-arcade (since 2026-12-26). Kept out by `.gitignore`: game files, `gamedata/`, `stbar.h`, `upstream/`, the Xcode project (run `xcodegen`) and `ios/Local.xcconfig` (holds `DEVELOPMENT_TEAM`).
