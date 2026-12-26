// The NES as one of the board's games: time, pad, pause, words and saves around the core. Plain C++, tested by tests/.
#include "nes.h"
#include "core.h"
#include "header.h"
#include <stdlib.h>
#include <string.h>

namespace {
const int W = NES_W, H = NES_H, OUT_W = 224;
const uint32_t CLOCK = 600988, FRAME_COST = 10000 * 1000;   // 60.0988 frames a second, times 10000; and times 1000 for ms
const int MAX_BEHIND = 6;                            // frames owed at most, so 5 in one go; beyond that the game just runs slower
const int TAP_FRAMES = 2;                            // a quick tap lasts this long, so a game that looks once a frame sees it
const uint32_t SAVE_QUIET = 1000, SAVE_BLOCK = 4096; // ms; one flash sector
const uint16_t BOTH = PAD_START | PAD_SELECT, BUTTONS = PAD_A | PAD_B | PAD_START | PAD_SELECT;

enum Mode { PLAY, PAUSE, BROKEN };
enum : uint8_t { DIM = 64, TEXT = 128, BOX = 129 };  // palette: 0-63 game, 64-127 the same, darker
const uint16_t COLORS[64] = {                        // NES_PALETTE_NOFRENDO from retro-go's palettes.h, as RGB565
  0x8410, 0x12B3, 0x41D6, 0x7114, 0x98B0, 0xB0AA, 0xA103, 0x81E0, 0x52C0, 0x1B80, 0x0402, 0x03E8, 0x038E, 0x0000, 0x0020, 0x0020,
  0xC618, 0x3C19, 0x6B1B, 0xA259, 0xC9F5, 0xD9EF, 0xCA68, 0xAB23, 0x7C01, 0x44C2, 0x1D47, 0x0D4D, 0x14D4, 0x39E7, 0x0841, 0x0841,
  0xFFFF, 0x865F, 0xB55F, 0xE49F, 0xFC3E, 0xFC38, 0xFCB1, 0xF56C, 0xC64A, 0x8F0B, 0x6790, 0x5796, 0x5F1C, 0x7BCF, 0x0861, 0x0861,
  0xFFFF, 0xAF9F, 0xDEBF, 0xFDFF, 0xFD9F, 0xFD9D, 0xFDF7, 0xFED2, 0xEFB0, 0xBFF1, 0x97F5, 0x87FB, 0x8FFF, 0xC638, 0x1082, 0x1082,
};

struct Game {
  Nes *nes;
  uint8_t px[W * H];
  uint16_t pal[256];
  uint32_t last, savedAt, credit;                    // credit: time not yet played, in FRAME_COST units
  uint8_t unsaved;                                   // a bit for each SAVE_BLOCK
  bool dirty;
  Mode mode;
  uint16_t tapped, hidden;                           // hidden: held since it closed the pause picture
  int tapLeft;
  uint32_t secondAt;
  NesSpeed count, speed;
};
Game *g = nullptr;

bool saveOne() {                                     // one block, since flash is slow; false: nothing left
  g->unsaved |= g->nes->wramDirty;
  g->nes->wramDirty = 0;
  if (!g->nes->battery || !g->unsaved) return false;
  int b = g->unsaved & 1 ? 0 : 1;
  g->unsaved &= ~(1 << b);
  host_save_write(g->nes->wram + b * SAVE_BLOCK, SAVE_BLOCK, b * SAVE_BLOCK);
  return true;
}

// The pad as the game reads it: A first, right last. A real pad cannot hold both ways, and games break if one does.
uint8_t toNes(uint16_t pad) {
  const uint16_t LR = PAD_LEFT | PAD_RIGHT, UD = PAD_UP | PAD_DOWN;
  if ((pad & LR) == LR) pad &= ~LR;
  if ((pad & UD) == UD) pad &= ~UD;
  static const uint16_t ORDER[8] = {PAD_A, PAD_B, PAD_SELECT, PAD_START, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT};
  uint8_t bits = 0;
  for (int i = 0; i < 8; i++) if (pad & ORDER[i]) bits |= 1 << i;
  return bits;
}

// ---------- Words on the picture ----------
const char LETTERS[] = "ADEGHIMNOPRSTU";
const uint8_t GLYPHS[][7] = {                        // 5 wide, top row first
  {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {14, 17, 16, 23, 17, 17, 15},
  {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14}, {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17},
  {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16}, {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30},
  {31, 4, 4, 4, 4, 4, 4}, {17, 17, 17, 17, 17, 17, 14}};

void words(const char *s, int y, int size) {         // centered
  int x = (W - ((int)strlen(s) * 6 - 1) * size) / 2;
  for (; *s; s++, x += 6 * size) {
    const char *l = strchr(LETTERS, *s);
    if (!l) continue;
    for (int j = 0; j < 7 * size; j++)
      for (int i = 0; i < 5 * size; i++)
        if (GLYPHS[l - LETTERS][j / size] >> (4 - i / size) & 1) g->px[(y + j) * W + x + i] = TEXT;
  }
}

void notice(int top, int bottom) {                   // the game goes dark behind a box
  for (int i = 0; i < W * H; i++) g->px[i] = i / W >= top && i / W < bottom ? BOX : (g->px[i] & 63) | DIM;
}

// ---------- What the board calls ----------
void stop() {
  if (!g) return;
  if (g->nes) while (saveOne()) {}
  nesClose(g->nes);
  free(g);
  g = nullptr;
}

bool start(uint32_t, char *err, int errLen) {
  stop();
  char title[17];
  uint32_t len = 0;
  const uint8_t *rom = host_rom(&len);
  if (!rom) { snprintf(err, errLen, "No game is loaded. Send one from the phone."); return false; }
  if (!nesHeaderOk(rom, len, title, err, errLen)) return false;
  g = (Game *)calloc(1, sizeof(Game));
  if (g) g->nes = nesOpen(rom);
  if (!g || !g->nes) { stop(); snprintf(err, errLen, "Not enough memory for this game."); return false; }
  if (g->nes->battery) host_save_read(g->nes->wram, NES_WRAM);
  for (int i = 0; i < 64; i++) {
    g->pal[i] = COLORS[i];
    g->pal[i | DIM] = COLORS[i] >> 1 & 0x7BEF;
  }
  g->pal[TEXT] = 0xFFFF;
  g->credit = FRAME_COST;                            // something to see at once
  return true;
}

void pause() {
  if (!g || g->mode != PLAY) return;
  g->mode = PAUSE;
  g->dirty = true;
  g->tapped = 0;
  notice(58, 114);
  words("PAUSED", 66, 3);
  words("PRESS START", 94, 2);
  while (saveOne()) {}                               // the board may be switched off next
}

void resume(const Pad &pad) {
  g->mode = PLAY;
  g->hidden = (pad.held | pad.pressed) & BUTTONS;    // the game must not see the press that brought it back
  g->credit = FRAME_COST;
}

void run(const Pad &pad, uint32_t ms, uint32_t dt) {
  if (dt > 1000) dt = 1000;
  uint64_t credit = g->credit + (uint64_t)dt * CLOCK;
  if (credit > (uint64_t)MAX_BEHIND * FRAME_COST) credit = (uint64_t)MAX_BEHIND * FRAME_COST;
  int due = credit / FRAME_COST;
  if (due && due % 2 == 0) due--;                    // odd steps, or things that blink every other frame would vanish
  g->credit = credit - (uint64_t)due * FRAME_COST;

  g->hidden &= pad.held & ~pad.pressed;
  if (pad.pressed) { g->tapped |= pad.pressed; g->tapLeft = TAP_FRAMES; }
  for (int i = 0; i < due && !g->nes->jammed; i++) {
    uint8_t buttons = toNes((pad.held & ~g->hidden) | g->tapped);
    if (g->tapLeft && !--g->tapLeft) g->tapped = 0;
    nesFrame(*g->nes, buttons, i == due - 1 ? g->px : nullptr);   // only the last one is seen
    g->count.game++;
  }
  if (g->nes->jammed) {
    g->mode = BROKEN;
    notice(42, 130);
    words("THIS GAME", 50, 2);
    words("STOPPED", 70, 2);
    words("USE THE MENU", 106, 2);
    g->dirty = true;
    return;
  }
  if (due) { g->dirty = true; g->count.drawn++; }
  if (g->nes->wramDirty) { g->unsaved |= g->nes->wramDirty; g->nes->wramDirty = 0; g->savedAt = ms; }
  else if (ms - g->savedAt >= SAVE_QUIET) saveOne();
}

bool frame(const Pad &pad, uint32_t ms, Frame *out) {
  if (!g) return false;
  uint32_t dt = ms - g->last;
  g->last = ms;
  uint16_t down = (pad.held & ~g->hidden) | pad.pressed;
  if (g->mode == PLAY && pad.pressed & BOTH && (down & BOTH) == BOTH) pause();
  else if (g->mode == PLAY) run(pad, ms, dt);
  else if (g->mode == PAUSE && pad.pressed & (PAD_START | PAD_A)) { resume(pad); run({pad.held, 0, false, 0}, ms, 0); }

  if (ms - g->secondAt >= 1000) {
    int took = ms - g->secondAt;
    g->speed = {(g->count.game * 1000 + took / 2) / took, (g->count.drawn * 1000 + took / 2) / took};
    g->count = {0, 0};
    g->secondAt = ms;
  }
  *out = {g->px, W, H, OUT_W, g->pal};
  bool draw = g->dirty;
  g->dirty = false;
  return draw;
}

void state(GameState *s) {
  *s = {!g || g->mode == BROKEN ? "over" : g->mode == PAUSE ? "pause" : "play", 0, 0, 1, 0};
}
}  // namespace

NesSpeed nesSpeed() { return g ? g->speed : NesSpeed{0, 0}; }

const GameApi nesApi = {"nes", start, frame, pause, state, stop};
