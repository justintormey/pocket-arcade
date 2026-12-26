// Plays original Game Boy files with Peanut-GB (peanut_gb.h, changed: see the top of it). Plain C++, tested by tests/gb.
#include "../game.h"
#include "gb.h"
#include "header.h"
#include <stdlib.h>
#include <string.h>

// The board build turns jump tables off; the emulator is one big switch and needs them.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2", "jump-tables")
#endif
#ifdef GB_IN_RAM                                     // ESP32 only: the busy code in RAM instead of flash
#define GB_HOT __attribute__((section(".iram1.gb")))
#define GB_HOT_DATA __attribute__((section(".dram1.gb")))
#endif
#define ENABLE_SOUND 0
#define PEANUT_GB_HIGH_LCD_ACCURACY 1
#include "peanut_gb.h"

namespace {
const int W = LCD_WIDTH, H = LCD_HEIGHT, OUT_W = 190;
const uint32_t CLOCK = 4194304, FRAME_COST = LCD_FRAME_CYCLES * 1000;   // clock ticks a second; ticks a frame, times 1000 for ms
const int MAX_BEHIND = 5;                            // frames to catch up in one go, then the game just runs slower
const int TAP_FRAMES = 2;                            // a quick tap lasts this long, so a game that looks once a frame sees it
const uint32_t SAVE_QUIET = 1000, SAVE_LATEST = 20000, SAVE_BLOCK = 4096;   // ms, ms, one flash sector
const uint16_t BOTH = PAD_START | PAD_SELECT, BUTTONS = PAD_A | PAD_B | PAD_START | PAD_SELECT;

enum Mode { PLAY, PAUSE, BROKEN };
enum : uint8_t { TEXT = 4, BOX = 5, DIM = 8 };       // palette: 0-3 game, 8-11 the same, darker
const uint8_t COLORS[4][3] = {{232, 244, 200}, {144, 196, 112}, {48, 112, 96}, {16, 32, 52}};

struct Game {
  gb_s gb;
  uint8_t px[W * H];
  uint16_t pal[256];
  uint8_t *ram;                                      // cartridge RAM, null if none
  uint32_t ramSize, last, changedAt, cleanAt, credit;  // cleanAt: when nothing was unsaved. credit: time not yet played, in FRAME_COST units
  uint8_t unsaved, due;                              // a bit for each SAVE_BLOCK of ram; due: being saved now
  bool battery, wrote, dirty, bad;
  Mode mode;
  uint16_t tapped, hidden;                           // hidden: held since it closed the pause picture
  int tapLeft;
  uint32_t secondAt;
  GbSpeed count, speed;
};
Game *g = nullptr;

// ---------- What the emulator calls ----------
uint8_t ramRead(gb_s *, const uint_fast32_t at) { return g->ram[at & (g->ramSize - 1)]; }
void ramWrite(gb_s *, const uint_fast32_t at, const uint8_t v) {
  uint32_t a = at & (g->ramSize - 1);
  if (g->ram[a] == v) return;
  g->ram[a] = v;
  if (g->battery) g->unsaved |= 1 << a / SAVE_BLOCK;
  g->wrote = true;
}
void broken(gb_s *, const gb_error_e, const uint16_t) { g->bad = true; }

// ---------- Saves ----------
bool saveOne() {                                     // one block, since flash is slow; false: nothing left, or it failed
  if (!g->unsaved) return false;
  int b = 0;
  while (!((g->due ? g->due : g->unsaved) >> b & 1)) b++;
  uint32_t at = b * SAVE_BLOCK, n = g->ramSize - at;
  host_save_write(g->ram + at, n < SAVE_BLOCK ? n : SAVE_BLOCK, at);
  if (!host_save_ok()) return false;
  g->unsaved &= ~(1 << b); g->due &= ~(1 << b);
  return true;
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
  for (int i = 0; i < W * H; i++) g->px[i] = i / W >= top && i / W < bottom ? BOX : (g->px[i] & 3) | DIM;
}

// ---------- What the board calls ----------
void stop() {
  if (!g) return;
  while (saveOne()) {}
  free(g->ram);
  free(g);
  g = nullptr;
}

bool start(uint32_t, char *err, int errLen) {
  stop();
  char title[17];
  uint32_t len = 0;
  const uint8_t *rom = host_rom(&len);
  if (!rom) { snprintf(err, errLen, "No game is loaded. Send one from the phone."); return false; }
  if (!gbHeaderOk(rom, len, title, err, errLen)) return false;
  g = (Game *)calloc(1, sizeof(Game));
  if (!g) { snprintf(err, errLen, "Not enough memory for this game."); return false; }
  g->gb.rom = rom;
  if (gb_init(&g->gb, ramRead, ramWrite, broken, nullptr) != GB_INIT_NO_ERROR) {
    stop();
    snprintf(err, errLen, "This game will not work here.");
    return false;
  }
  if (g->gb.cart_ram) {
    g->ramSize = gbHeaderRamSize(rom);
    g->ram = (uint8_t *)malloc(g->ramSize);
    if (!g->ram) { stop(); snprintf(err, errLen, "Not enough memory for this game."); return false; }
    memset(g->ram, 0xFF, g->ramSize);
    g->battery = gbHeaderBattery(rom);
    if (g->battery) host_save_read(g->ram, g->ramSize);
  }
  for (int i = 0; i < 4; i++) {
    const uint8_t *c = COLORS[i];
    auto rgb = [](int r, int gr, int b) { return (uint16_t)((r & 0xF8) << 8 | (gr & 0xFC) << 3 | b >> 3); };
    g->pal[i] = rgb(c[0], c[1], c[2]);
    g->pal[i | DIM] = rgb(c[0] / 2, c[1] / 2, c[2] / 2);
  }
  g->pal[TEXT] = g->pal[0];
  g->pal[BOX] = g->pal[3];
  g->credit = FRAME_COST;                            // something to see at once
  return true;
}

void pause() {
  if (!g || g->mode != PLAY) return;
  g->mode = PAUSE;
  g->dirty = true;
  g->tapped = 0;
  notice(44, 100);
  words("PAUSED", 52, 3);
  words("PRESS START", 80, 2);
  while (saveOne()) {}                               // the board may be switched off next
}

void resume(const Pad &pad) {
  g->mode = PLAY;
  g->hidden = (pad.held | pad.pressed) & BUTTONS;    // the game must not see the press that brought it back
  g->credit = FRAME_COST;
  memset(g->px, 0, sizeof g->px);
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
  for (int i = 0; i < due && !g->bad; i++) {
    g->gb.direct.joypad = ~((pad.held & ~g->hidden) | g->tapped);
    if (g->tapLeft && !--g->tapLeft) g->tapped = 0;
    g->gb.fb = i == due - 1 ? g->px : nullptr;       // only the last one is seen
    gb_run_frame(&g->gb);
    g->count.game++;
  }
  if (g->bad) {
    g->mode = BROKEN;
    notice(28, 116);
    words("THIS GAME", 36, 2);
    words("STOPPED", 56, 2);
    words("USE THE MENU", 92, 2);
    g->dirty = true;
    return;
  }
  if (due) { g->dirty = true; g->count.drawn++; }
  // Save when the game has stopped writing, or now and then if it never stops.
  if (g->wrote) { g->wrote = false; g->changedAt = ms; }
  if (!g->unsaved) g->cleanAt = ms;
  else if (!g->due && (ms - g->changedAt >= SAVE_QUIET || ms - g->cleanAt >= SAVE_LATEST)) { g->due = g->unsaved; g->cleanAt = ms; }
  if (g->due && !saveOne()) { g->due = 0; g->changedAt = ms; }     // failed: try again later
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

GbSpeed gbSpeed() { return g ? g->speed : GbSpeed{0, 0}; }

const GameApi gbApi = {"gb", start, frame, pause, state, stop};
