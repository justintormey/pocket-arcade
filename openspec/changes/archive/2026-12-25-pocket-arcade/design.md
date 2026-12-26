# Design: the contract every part is built to

Names (no Nintendo, Tetris or Game Boy marks in the product name, icon or art): app and Wi-Fi are **Pocket Arcade** /
SSID `PocketArcade` (open). The bricks game is **Brickfall**. "Game Boy" may be used in text only to say which files load.
Firmware 0.2.0, app 0.2.0.

## Files and owners
- `doom/doom.ino`, `doom/phone.h`, `doom/partitions.csv`, `doom/src/board.h`, `doom/src/engine/*`, `doom/menu.*`, `flash.sh`, `tools/`: firmware core
- `doom/src/bricks/`: Brickfall. `doom/src/gb/`: Game Boy (Peanut-GB). Pure C++/C, no Arduino includes, host-testable
- `ios/`: the app (xcodegen `project.yml`). `tests/`: host tests, one folder per part
- `doom/src/game.h`: the shared interface below

## Game interface (`doom/src/game.h`)
```cpp
enum : uint16_t { PAD_A=1, PAD_B=2, PAD_SELECT=4, PAD_START=8, PAD_RIGHT=16, PAD_LEFT=32, PAD_UP=64, PAD_DOWN=128 };
struct Pad { uint16_t held, pressed; bool tiltOn; int8_t tilt; };   // pressed = went down since last frame, even if already up; tilt -100..100
struct Frame { uint8_t *px; int w, h, outW; const uint16_t *pal; };  // 8-bit pixels, RGB565 palette (host byte order), outW = width on the 320x172 screen
struct GameState { const char *state; int score, best, level, lines; };  // state: "play" "pause" "over"
struct GameApi {
  const char *id;                         // "bricks", "gb"
  bool (*start)(uint32_t seed, char *err, int errLen);   // allocates from the heap; false + plain-words reason
  bool (*frame)(const Pad &, uint32_t ms, Frame *out);   // ms = time since start; true = out needs drawing
  void (*pause)();                        // idempotent; START or A resumes
  void (*state)(GameState *);
  void (*stop)();                         // frees everything
};
extern const GameApi bricksApi, gbApi;
```
Host services a game may call, `extern "C"` in the same header: `int host_kv_get(const char *key,int dflt); void host_kv_set(const char *key,int v);`
and for gb: `const uint8_t *host_rom(uint32_t *len); int host_save_read(uint8_t *to,uint32_t n); void host_save_write(const uint8_t *from,uint32_t n,uint32_t at);`

## Memory and flash
About 188 KB heap is free before a game starts; biggest block about 168 KB. Leave 32 KB free. Never put big buffers in statics.
Partitions: app0 0x10000 size 0x210000; `save` 0x220000 size 0x10000; `wad` 0x230000 size 0x4D0000 (type 66/6);
`rom` 0x700000 size 0x100000. ROM name, size and valid flag live in NVS, set only after a complete checked upload.
"The game already on the board is kept" holds for every check made on the first 0x150 bytes and the length, before erasing.
A transfer that breaks later leaves no loaded game, and the app says so.
Saves: two 32 KB slots in `save`, so a new game does not wipe the old one's save until its own is needed. The last 4 KB of `wad` (0x4CF000) is a
spare: a block is copied there first and the `redo` flag is set in NVS, so a power cut in the middle of a write is repaired at the next start.
`host_save_ok()` tells a game whether its last write worked.
Since 0.2.1 `ggb` means "the loaded game": the board looks at the file's header and starts `gbApi` or `nesApi`.

## Changing games
No restart when it can be avoided, so the phone stays on the Wi-Fi. Menu, bricks and gb are GameApi loops in one task.
Doom takes its zone from the heap and runs its own task; leaving it ends that task at a safe point (a call from its own task,
display idle) and frees the zone. Its globals are not reusable, so starting Doom a second time restarts the board straight into Doom.

## Protocol: WebSocket `ws://192.168.4.1/ws`, text
App to board:
- `b<hex>` held PAD_ bits. Sent on change and at least once a second (heartbeat)
- `m<hex>` Doom bits, only while Doom runs: 1 use 2 fire 4 step-left 8 step-right 10 up 20 down 40 left 80 right 100 menu 200 map (9 = gun)
- `t<int>` tilt -100..100, up to 30 a second; `tx` tilt off
- `gmenu` `gdoom` `gbricks` `ggb` change game; `p` pause
- `?` ask for state
Board to app: JSON after every message except `t`, and pushed when the state changes:
`{"v":"0.2.0","game":"menu|doom|bricks|gb","state":"menu|play|pause|over|load","score":0,"best":0,"level":1,"lines":0,"rom":"TITLE or empty","romMax":1048576,"err":""}`
Upload: `POST http://192.168.4.1/rom?name=<percent-encoded>` raw body with Content-Length, from the menu only.
200 `{"ok":true,"rom":"TITLE"}`; 4xx/5xx `{"ok":false,"err":"plain words"}`. The board shows progress and keeps answering `/ws`.
One phone controls at a time: the newest connection wins. No message for 5 s = phone gone: release all, pause (Doom opens its menu).
The web page at `/` stays as a fallback controller.
Wi-Fi: no captive portal. Drop the DNS catch-all and offer no router by DHCP, so the iPhone stays joined and keeps using mobile data for the internet.

## Test bridge
The Mac cannot join the board's Wi-Fi during tests. The board also takes protocol text over USB serial:
`>` + message + newline is handled exactly as a WebSocket message and answers `<` + JSON + newline;
`U<size> <name>` + newline then raw bytes is an upload through the same code (flow control: board sends `+` per 4096 bytes accepted), ends with `<`JSON.
`tools/bridge.py` serves the same WebSocket and `POST /rom` on localhost:8172 and relays to serial, so the simulator app plays the real board.
The app takes the board address from a launch argument `-board localhost:8172` (default 192.168.4.1), which also skips joining Wi-Fi.
Screenshots: serial `s` answers `SHOT <w> <h> <outW>\n`, 256 RGB565 entries little-endian, then w*h bytes; `tools/board.py` saves a PNG.
