// Brickfall: falling bricks for the 320x172 screen. Plain C++, no Arduino, tested by tests/bricks.
#include "../game.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
const int SCR_W = 320, SCR_H = 172, COLS = 10, ROWS = 20, CELL = 8, WELL_X = 120, WELL_Y = 6;
const int REPEAT_FIRST = 180, REPEAT_NEXT = 50;      // ms, LEFT and RIGHT held
const int SOFT_MS = 45, SLIDE_MS = 25;               // ms a cell: DOWN held, tilt slide
const int LOCK_MS = 500, LOCK_MOVES = 15;            // time to nudge a landed piece, and how often that starts over
const int FLASH_STEP = 40, FLASH_STEPS = 10;
const int OVER_WAIT = 700;                           // so a button mashed at the end doesn't skip the score
const int TILT_FULL = 90, TILT_STEADY = 6;
const int ROWS_PER_LEVEL = 8, MAX_SCORE = 999999;
const int FALL_MS[] = {900, 780, 670, 570, 490, 420, 360, 310, 260, 220, 190, 160, 140, 120, 100};
const int ROW_POINTS[] = {0, 10, 30, 60, 100};       // times the level; a landed piece is 1 point

enum Mode { PLAY, PAUSE, OVER };
enum { UP = 1, RIGHT = 2, DOWN = 4, LEFT = 8 };      // which neighbours belong to the same piece

struct Piece { uint8_t size, cells[4][2]; };         // x, y in a size x size box
const Piece PIECES[7] = {
  {4, {{0, 1}, {1, 1}, {2, 1}, {3, 1}}}, {2, {{0, 0}, {1, 0}, {0, 1}, {1, 1}}},
  {3, {{1, 0}, {0, 1}, {1, 1}, {2, 1}}}, {3, {{1, 0}, {2, 0}, {0, 1}, {1, 1}}},
  {3, {{0, 0}, {1, 0}, {1, 1}, {2, 1}}}, {3, {{0, 0}, {0, 1}, {1, 1}, {2, 1}}},
  {3, {{2, 0}, {0, 1}, {1, 1}, {2, 1}}}};
const int8_t NUDGES[][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, 1}, {-1, 1}, {1, 1}, {-2, 0}, {2, 0}, {0, -1}, {-1, -1}, {1, -1}, {0, -2}};

enum : uint8_t { WALL, MORTAR, FRAME, FRAME_DARK, WELL, DOTS, TEXT, GOLD, WHITE, INK, SHADES = 16 };   // 4 shades a piece from SHADES
enum { BASE, LIGHT, EDGE, GHOST };
const uint8_t COLORS[10][3] = {{84, 34, 30}, {64, 24, 24}, {226, 178, 112}, {128, 80, 44}, {255, 244, 218}, {236, 218, 184},
                               {255, 240, 208}, {255, 200, 60}, {255, 255, 255}, {44, 20, 24}};
const uint8_t PIECE_RGB[7][3] = {{214, 36, 100}, {44, 70, 170}, {40, 140, 66}, {236, 120, 16}, {0, 146, 160}, {120, 60, 176}, {128, 78, 40}};

struct Game {
  uint8_t px[SCR_W * SCR_H], well[ROWS][COLS];       // well cell: 0 empty, else kind+1 | neighbours << 4
  uint16_t pal[256], queued;                         // queued: presses made while rows flash
  uint32_t rng, last;
  uint8_t bag[7], fullRows[4];
  int bagLeft, fullCount, kind, next, rot, x, y;
  int fall, landed, landedMoves, dir, repeat, slide, flash, flashStep, overFor;
  int tilt;
  bool tiltWas, follow, dirty, newBest;
  Mode mode;
  int score, best, level, lines;
};
Game *g = nullptr;

// ---------- Rules ----------
uint32_t rnd() {
  uint32_t z = g->rng += 0x9E3779B9;
  z = (z ^ z >> 16) * 0x85EBCA6B;
  z = (z ^ z >> 13) * 0xC2B2AE35;
  return z ^ z >> 16;
}

int draw() {                                         // every kind once, shuffled, before any comes again
  if (!g->bagLeft) {
    for (int i = 0; i < 7; i++) g->bag[i] = i;
    for (int i = 6; i > 0; i--) { int j = rnd() % (i + 1); uint8_t t = g->bag[i]; g->bag[i] = g->bag[j]; g->bag[j] = t; }
    g->bagLeft = 7;
  }
  return g->bag[--g->bagLeft];
}

void cellAt(int kind, int rot, int i, int *cx, int *cy) {
  const Piece &p = PIECES[kind];
  int x = p.cells[i][0], y = p.cells[i][1];
  while (rot--) { int t = x; x = p.size - 1 - y; y = t; }
  *cx = x; *cy = y;
}

int links(int kind, int rot, int i) {
  int x, y, ox, oy, l = 0;
  cellAt(kind, rot, i, &x, &y);
  for (int j = 0; j < 4; j++) {
    cellAt(kind, rot, j, &ox, &oy);
    if (ox == x) l |= oy == y - 1 ? UP : oy == y + 1 ? DOWN : 0;
    if (oy == y) l |= ox == x - 1 ? LEFT : ox == x + 1 ? RIGHT : 0;
  }
  return l;
}

bool fits(int x, int y, int rot) {
  for (int i = 0, cx, cy; i < 4; i++) {
    cellAt(g->kind, rot, i, &cx, &cy);
    cx += x; cy += y;
    if (cx < 0 || cx >= COLS || cy < 0 || cy >= ROWS || g->well[cy][cx]) return false;
  }
  return true;
}

void saveBest() {
  if (g->score <= g->best) return;
  g->best = g->score;
  host_kv_set("bricks_best", g->best);
}

void addScore(int n) {
  g->score = g->score + n > MAX_SCORE ? MAX_SCORE : g->score + n;
  if (g->score > g->best) g->newBest = true;
}

void spawn() {
  g->kind = g->next; g->next = draw();
  g->rot = 0;
  g->x = (COLS - PIECES[g->kind].size) / 2;
  g->y = g->kind == 0 ? -1 : 0;                      // the long one starts in the middle of its box
  g->fall = g->landed = g->landedMoves = 0;
  g->follow = g->dirty = true;
  if (fits(g->x, g->y, 0)) return;
  g->mode = OVER; g->overFor = 0;
  saveBest();
}

void newGame() {
  memset(g->well, 0, sizeof g->well);
  g->bagLeft = g->fullCount = g->score = g->lines = g->dir = g->queued = 0;
  g->level = 1; g->mode = PLAY; g->newBest = false;
  g->next = draw();
  spawn();
}

bool moveTo(int x, int y, int rot) {
  if (!fits(x, y, rot)) return false;
  g->x = x; g->y = y; g->rot = rot;
  if (g->landed && g->landedMoves < LOCK_MOVES) { g->landed = 0; g->landedMoves++; }
  return true;
}

void turn(int by) {
  if (g->kind == 1) return;                          // the square looks the same every way
  for (auto &n : NUDGES) if (moveTo(g->x + n[0], g->y + n[1], (g->rot + by) & 3)) return;
}

void land() {
  for (int i = 0, cx, cy; i < 4; i++) {
    cellAt(g->kind, g->rot, i, &cx, &cy);
    g->well[g->y + cy][g->x + cx] = (g->kind + 1) | links(g->kind, g->rot, i) << 4;
  }
  addScore(1);
  g->dirty = true;
  for (int y = 0; y < ROWS; y++) if (!memchr(g->well[y], 0, COLS)) g->fullRows[g->fullCount++] = y;
  if (!g->fullCount) return spawn();
  addScore(ROW_POINTS[g->fullCount] * g->level);
  g->lines += g->fullCount;
  g->level = 1 + g->lines / ROWS_PER_LEVEL;
  g->flash = g->flashStep = 0;
}

void removeRows() {
  for (int i = 0; i < g->fullCount; i++) {           // top to bottom, so the rows below stay where they were
    int r = g->fullRows[i];
    for (int x = 0; x < COLS; x++) {                 // cut pieces get a clean edge
      if (r > 0) g->well[r - 1][x] &= ~(DOWN << 4);
      if (r < ROWS - 1) g->well[r + 1][x] &= ~(UP << 4);
    }
    memmove(g->well[1], g->well[0], r * COLS);
    memset(g->well[0], 0, COLS);
  }
  g->fullCount = 0;
}

// ---------- Controls ----------
int tiltX() {                                        // the box x that puts the piece at the tilted column
  int lo = 9, hi = 0;
  for (int i = 0, cx, cy; i < 4; i++) { cellAt(g->kind, g->rot, i, &cx, &cy); if (cx < lo) lo = cx; if (cx > hi) hi = cx; }
  int room = COLS - 1 - (hi - lo);
  return ((g->tilt + TILT_FULL) * room + TILT_FULL) / (2 * TILT_FULL) - lo;
}

void tiltMove(const Pad &pad, int dt) {
  if (!pad.tiltOn) { g->tiltWas = false; return; }
  int t = pad.tilt < -TILT_FULL ? -TILT_FULL : pad.tilt > TILT_FULL ? TILT_FULL : pad.tilt;
  if (!g->tiltWas) { g->tilt = t; g->tiltWas = g->follow = true; }
  if (abs(t - g->tilt) > TILT_STEADY) {              // a button move stands until the phone picks another column
    int was = tiltX();
    g->tilt = t;
    if (tiltX() != was) g->follow = true;
  }
  if (!g->follow) return;
  for (g->slide += dt; g->slide >= SLIDE_MS; g->slide -= SLIDE_MS) {
    int to = tiltX();
    if (to != g->x) moveTo(g->x + (to > g->x ? 1 : -1), g->y, g->rot);
  }
}

void sideMove(uint16_t held, uint16_t pressed, int dt) {
  auto step = [](int d) { moveTo(g->x + d, g->y, g->rot); g->follow = false; };
  if (pressed & PAD_LEFT) { step(-1); g->dir = -1; g->repeat = REPEAT_FIRST; }
  if (pressed & PAD_RIGHT) { step(1); g->dir = 1; g->repeat = REPEAT_FIRST; }
  bool l = held & PAD_LEFT, r = held & PAD_RIGHT;
  int want = l && r ? g->dir : r - l;                // both held: the last one pressed wins
  if (want != g->dir) { g->dir = want; g->repeat = REPEAT_FIRST; return; }
  if (!want || pressed & (PAD_LEFT | PAD_RIGHT)) return;
  for (g->repeat -= dt; g->repeat <= 0; g->repeat += REPEAT_NEXT) step(want);
}

void play(const Pad &pad, int dt) {
  uint16_t pressed = pad.pressed | g->queued;
  g->queued = 0;
  if (g->fullCount) {
    g->flash += dt < FLASH_STEP ? dt : FLASH_STEP;   // a slow frame must not skip a blink
    if (g->flash < FLASH_STEP * FLASH_STEPS) {
      g->queued = pressed;
      if (g->flash / FLASH_STEP != g->flashStep) { g->flashStep = g->flash / FLASH_STEP; g->dirty = true; }
      return;
    }
    removeRows();
    spawn();
    if (g->mode != PLAY) return;
  }
  const int x = g->x, y = g->y, rot = g->rot;
  if (pressed & PAD_A) turn(1);
  if (pressed & PAD_B) turn(-1);
  sideMove(pad.held, pressed, dt);
  tiltMove(pad, dt);
  if (pressed & PAD_UP) {
    while (fits(g->x, g->y + 1, g->rot)) g->y++;
    return land();
  }
  int every = FALL_MS[g->level > 15 ? 14 : g->level - 1];
  if (pad.held & PAD_DOWN && every > SOFT_MS) every = SOFT_MS;
  if (g->fall > every) g->fall = every;
  g->fall += dt;
  if (pressed & PAD_DOWN) g->fall = every;           // a tap is always one row
  for (; g->fall >= every && fits(g->x, g->y + 1, g->rot); g->fall -= every) g->y++;
  if (fits(g->x, g->y + 1, g->rot)) { if (g->landedMoves < LOCK_MOVES) g->landed = 0; }
  else if ((g->landed += dt) >= LOCK_MS) return land();
  if (g->x != x || g->y != y || g->rot != rot) g->dirty = true;
}

// ---------- Picture ----------
const uint8_t FONT[][5] = {                          // 5x7, one byte a column, low bit on top: 0-9, A-Z, !
  {0x3E, 0x41, 0x41, 0x41, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00}, {0x62, 0x51, 0x49, 0x49, 0x46}, {0x22, 0x41, 0x49, 0x49, 0x36},
  {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39}, {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
  {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E},
  {0x7E, 0x09, 0x09, 0x09, 0x7E}, {0x7F, 0x49, 0x49, 0x49, 0x36}, {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x41, 0x41, 0x41, 0x3E},
  {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 0x09, 0x09, 0x09, 0x01}, {0x3E, 0x41, 0x49, 0x49, 0x3A}, {0x7F, 0x08, 0x08, 0x08, 0x7F},
  {0x00, 0x41, 0x7F, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3F, 0x01}, {0x7F, 0x08, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40},
  {0x7F, 0x02, 0x0C, 0x02, 0x7F}, {0x7F, 0x04, 0x08, 0x10, 0x7F}, {0x3E, 0x41, 0x41, 0x41, 0x3E}, {0x7F, 0x09, 0x09, 0x09, 0x06},
  {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 0x09, 0x19, 0x29, 0x46}, {0x26, 0x49, 0x49, 0x49, 0x32}, {0x01, 0x01, 0x7F, 0x01, 0x01},
  {0x3F, 0x40, 0x40, 0x40, 0x3F}, {0x1F, 0x20, 0x40, 0x20, 0x1F}, {0x3F, 0x40, 0x38, 0x40, 0x3F}, {0x63, 0x14, 0x08, 0x14, 0x63},
  {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}, {0x00, 0x00, 0x5F, 0x00, 0x00}};

void rect(int x, int y, int w, int h, uint8_t c) { for (int r = y; r < y + h; r++) memset(g->px + r * SCR_W + x, c, w); }

void text(int mid, int y, int size, uint8_t c, const char *s) {   // centred on mid
  int x = mid - ((int)strlen(s) * 6 - 1) * size / 2;
  for (; *s; s++, x += 6 * size) {
    if (*s == ' ') continue;
    const uint8_t *f = FONT[*s == '!' ? 36 : *s <= '9' ? *s - '0' : *s - 'A' + 10];
    for (int i = 0; i < 35; i++) if (f[i / 7] >> i % 7 & 1) rect(x + i / 7 * size, y + i % 7 * size, size, size, c);
  }
}

void number(int mid, int y, int size, uint8_t c, const char *label, int n) {
  char s[24];
  snprintf(s, sizeof s, "%s%d", label, n);
  text(mid, y, size, c, s);
}

void brick(int x, int y, int zoom, int kind, int l, bool ghost) {   // joined to its neighbours, round where it ends
  const uint8_t c = SHADES + kind * 4;
  for (int py = 0; py < CELL; py++) for (int px = 0; px < CELL; px++) {
    bool u = !py && !(l & UP), d = py == CELL - 1 && !(l & DOWN), a = !px && !(l & LEFT), b = px == CELL - 1 && !(l & RIGHT);
    if ((u || d) && (a || b)) continue;
    bool edge = u || d || a || b, dot = (px == 3 || px == 4) && (py == 3 || py == 4);
    if (ghost && !edge) continue;
    rect(x + px * zoom, y + py * zoom, zoom, zoom, c + (ghost ? GHOST : edge ? EDGE : dot ? LIGHT : BASE));
  }
}

void piece(int x, int y, int zoom, int kind, int rot, bool ghost) {
  for (int i = 0, cx, cy; i < 4; i++) {
    cellAt(kind, rot, i, &cx, &cy);
    brick(x + cx * CELL * zoom, y + cy * CELL * zoom, zoom, kind, links(kind, rot, i), ghost);
  }
}

void flashRows() {                                   // two blinks, then the row opens from the middle
  for (int i = 0; i < g->fullCount; i++) {
    int y = WELL_Y + g->fullRows[i] * CELL, s = g->flashStep;
    if (s < 4) { rect(WELL_X, y, COLS * CELL, CELL, s & 1 ? WHITE : GOLD); continue; }
    int half = (s - 3) * COLS * CELL / 2 / (FLASH_STEPS - 3), mid = WELL_X + COLS * CELL / 2;
    rect(mid - half, y, half * 2, CELL, WELL);
    rect(mid - half, y, 3, CELL, GOLD); rect(mid + half - 3, y, 3, CELL, GOLD);
  }
}

void card(int w, int h) {
  int x = (SCR_W - w) / 2, y = (SCR_H - h) / 2;
  rect(x, y, w, h, GOLD); rect(x + 3, y + 3, w - 6, h - 6, INK);
}

void paint() {
  const int best = g->score > g->best ? g->score : g->best;
  rect(0, 0, SCR_W, SCR_H, WALL);
  for (int y = 0; y < SCR_H; y += 12) {
    rect(0, y, SCR_W, 1, MORTAR);
    for (int x = y / 12 % 2 * 14; x < SCR_W; x += 28) rect(x, y, 1, SCR_H - y < 12 ? SCR_H - y : 12, MORTAR);
  }
  rect(WELL_X - 5, 0, COLS * CELL + 10, SCR_H, FRAME_DARK);
  rect(WELL_X - 4, 1, COLS * CELL + 8, SCR_H - 2, FRAME);
  rect(WELL_X, WELL_Y, COLS * CELL, ROWS * CELL, WELL);
  for (int y = 1; y < ROWS; y++) for (int x = 1; x < COLS; x++) rect(WELL_X + x * CELL, WELL_Y + y * CELL, 1, 1, DOTS);

  text(57, 8, 2, FRAME, "SCORE"); number(57, 27, 3, WHITE, "", g->score);
  text(57, 64, 2, FRAME, "BEST"); number(57, 83, 3, g->newBest ? GOLD : TEXT, "", best);
  text(57, 120, 2, FRAME, "ROWS"); number(57, 139, 3, TEXT, "", g->lines);
  text(263, 8, 2, FRAME, "NEXT");
  rect(225, 28, 76, 44, WELL);
  const int size = PIECES[g->next].size;
  piece(263 - size * CELL, g->next == 0 ? 26 : 34, 2, g->next, 0, false);
  text(263, 92, 2, FRAME, "LEVEL"); number(263, 113, 5, WHITE, "", g->level);

  for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLS; x++) {
    int c = g->well[y][x];
    if (c) brick(WELL_X + x * CELL, WELL_Y + y * CELL, 1, (c & 7) - 1, c >> 4, false);
  }
  if (g->fullCount) flashRows();
  else if (g->mode != OVER) {
    int y = g->y;
    while (fits(g->x, y + 1, g->rot)) y++;
    piece(WELL_X + g->x * CELL, WELL_Y + y * CELL, 1, g->kind, g->rot, true);
    piece(WELL_X + g->x * CELL, WELL_Y + g->y * CELL, 1, g->kind, g->rot, false);
  }
  if (g->mode == PAUSE) {
    card(200, 84);
    text(160, 58, 4, WHITE, "PAUSED"); text(160, 101, 2, GOLD, "A TO PLAY");
  }
  if (g->mode == OVER) {
    card(270, 156);
    text(160, 20, 4, WHITE, "GAME OVER");
    number(160, 62, 3, WHITE, "SCORE ", g->score);
    if (g->newBest) text(160, 96, 3, GOLD, "NEW BEST!");
    else number(160, 96, 3, FRAME, "BEST ", best);
    text(160, 136, 2, TEXT, "A TO PLAY AGAIN");
  }
}

// ---------- What the board calls ----------
uint16_t rgb(int r, int gr, int b) { return (r & 0xF8) << 8 | (gr & 0xFC) << 3 | b >> 3; }

void stop() {
  if (!g) return;
  saveBest();
  free(g);
  g = nullptr;
}

bool start(uint32_t seed, char *err, int errLen) {
  stop();
  g = (Game *)calloc(1, sizeof(Game));
  if (!g) { snprintf(err, errLen, "Not enough memory"); return false; }
  for (int i = 0; i < 10; i++) g->pal[i] = rgb(COLORS[i][0], COLORS[i][1], COLORS[i][2]);
  for (int i = 0; i < 7; i++) {
    const uint8_t *c = PIECE_RGB[i];
    uint16_t *p = g->pal + SHADES + i * 4;
    auto mix = [&](int to, int part) { return rgb(c[0] + (to - c[0]) * part / 100, c[1] + (to - c[1]) * part / 100, c[2] + (to - c[2]) * part / 100); };
    p[BASE] = mix(0, 0); p[LIGHT] = mix(255, 65); p[EDGE] = mix(0, 40); p[GHOST] = mix(255, 45);
  }
  g->rng = seed;
  g->best = host_kv_get("bricks_best", 0);
  newGame();
  return true;
}

void pause() {
  if (!g || g->mode != PLAY) return;
  g->mode = PAUSE; g->dirty = true;
  saveBest();                                        // the board may be switched off next
}

bool frame(const Pad &pad, uint32_t ms, Frame *out) {
  if (!g) return false;
  uint32_t dt = ms - g->last;
  g->last = ms;
  if (dt > 100) dt = 100;                            // after a hiccup the piece must not jump
  if (g->mode == PLAY) {
    if (pad.pressed & PAD_START) { g->queued |= pad.pressed & ~PAD_START; pause(); }
    else play(pad, dt);
  } else if (g->mode == PAUSE) {
    if (pad.pressed & (PAD_START | PAD_A)) {
      g->mode = PLAY;
      g->dirty = !g->dirty;                          // paused since the last frame and never drawn: nothing changed
      g->queued |= pad.pressed & ~(PAD_START | PAD_A);
    }
  } else {
    g->overFor += dt;
    if (g->overFor >= OVER_WAIT && pad.pressed & (PAD_START | PAD_A)) newGame();
  }
  *out = {g->px, SCR_W, SCR_H, SCR_W, g->pal};
  if (!g->dirty) return false;
  g->dirty = false;
  paint();
  return true;
}

void state(GameState *s) {
  *s = {"over", 0, 0, 1, 0};
  if (!g) return;
  *s = {g->mode == PLAY ? "play" : g->mode == PAUSE ? "pause" : "over", g->score, g->score > g->best ? g->score : g->best, g->level, g->lines};
}
}  // namespace

const GameApi bricksApi = {"bricks", start, frame, pause, state, stop};
