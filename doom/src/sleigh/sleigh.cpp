// Sleigh Run: fly Santa through the candy canes. Plain C++, no Arduino, tested by tests/sleigh.
#include "../game.h"
#include "../font.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
const int W = 320, H = 172, GROUND = 160, SX = 70;   // SX: the sleigh never moves sideways
const int CANE_W = 24, SPACING = 140, CANES = 3, SNOW = 45, BITS = 40, HILLS = 512;
const float GRAVITY = 480, FLAP = -165, START_SPEED = 90, MAX_SPEED = 170, TOP = 9, FLOOR = GROUND - 8;
const float WORLD = 245760;                          // every scrolling layer repeats here
const int START_GAP = 84, MIN_GAP = 58;
const int OVER_WAIT = 800;                           // so a button mashed at the end doesn't skip the score
const int MAX_DT = 50;                               // ms; after a hiccup the sleigh must not jump
const uint16_t FLY = PAD_A | PAD_B | PAD_UP;

enum Mode { READY, PLAY, PAUSE, OVER };              // READY: the title, flying by itself

enum : uint8_t { SKY, FAR = 86, NEAR, WHITE, RED, GOLD, BROWN, DARK, SKIN, BLACK, SHADOW, STAR, MOON, CRATER, CANE_EDGE, CAP_EDGE,
                 GIFT, GREEN, BLUE, TRACK, SLEIGH, GLOW, NOSE, PALE, COLORS };       // SKY: one shade every two rows
const uint8_t RGB[COLORS - FAR][3] = {{45, 60, 115}, {95, 120, 175}, {255, 255, 255}, {225, 25, 40}, {255, 200, 40}, {150, 90, 45},
  {80, 45, 20}, {255, 205, 165}, {0, 0, 0}, {5, 8, 25}, {130, 140, 190}, {255, 245, 205}, {230, 218, 175}, {150, 30, 50}, {170, 200, 230},
  {40, 190, 90}, {60, 220, 90}, {80, 170, 255}, {190, 210, 235}, {200, 20, 35}, {130, 20, 50}, {255, 40, 40}, {140, 230, 255}};

struct Cane { float x; int mid, gap; bool passed; };
struct Flake { float x, y, v; };
struct Bit { float x, y, vx, vy, life; uint8_t c; };

struct Game {
  uint8_t px[W * H];
  uint16_t pal[256];
  int8_t farHill[HILLS], nearHill[HILLS];
  Cane canes[CANES];
  Flake snow[SNOW];
  Bit bits[BITS];
  float y, vy, world;
  uint32_t rng, last, clock;                         // clock: game time in ms, stands still while paused
  int overFor, score, best;
  Mode mode;
  bool dirty, newBest;
};
Game *g = nullptr;

// ---------- Rules ----------
int rnd(int from, int to) {                          // from..to, both included
  uint32_t z = g->rng += 0x9E3779B9;
  z = (z ^ z >> 16) * 0x85EBCA6B;
  z = (z ^ z >> 13) * 0xC2B2AE35;
  return from + (int)((z ^ z >> 16) % (uint32_t)(to - from + 1));
}

void burst(float x, float y, int n, bool confetti) {
  const uint8_t colors[] = {RED, GOLD, WHITE, GREEN, BLUE};
  for (auto &b : g->bits) {
    if (n <= 0) return;
    if (b.life > 0) continue;
    b = {x, y, (float)rnd(-110, 110), (float)rnd(-150, 50), rnd(35, 90) / 100.0f, confetti ? colors[rnd(0, 4)] : (uint8_t)GOLD};
    n--;
  }
}

void setCane(Cane &c, float x, int before) {         // the gaps shrink, and the next one is never far from the last
  c.gap = START_GAP - g->score < MIN_GAP ? MIN_GAP : START_GAP - g->score;
  int lo = c.gap / 2 + 14, hi = GROUND - c.gap / 2 - 12, mid = before + rnd(-45, 45);
  c.mid = mid < lo ? lo : mid > hi ? hi : mid;
  c.x = x; c.passed = false;
}

void reset() {
  g->score = 0; g->y = 75; g->vy = 0; g->newBest = false;
  int mid = 80;
  for (int i = 0; i < CANES; i++) { setCane(g->canes[i], W + 20 + i * SPACING, mid); mid = g->canes[i].mid; }
}

void flap() { g->vy = FLAP; burst(SX - 18, g->y + 6, 3, false); }

void newGame() { reset(); g->mode = PLAY; flap(); }

void saveBest() {
  if (g->mode == READY || g->score <= g->best) return;       // points scored by the title don't count
  g->best = g->score; g->newBest = true;
  host_kv_set("sleigh_best", g->best);
}

void crash() {
  if (g->mode == READY) return reset();
  g->mode = OVER; g->overFor = 0;
  if (g->y > FLOOR) g->y = FLOOR;
  burst(SX, g->y, 30, true);
  saveBest();
}

void pilot() {                                       // flies the title
  const Cane *next = nullptr;
  for (auto &c : g->canes) if (c.x + CANE_W >= SX - 16 && (!next || c.x < next->x)) next = &c;
  if (next && g->y > next->mid + 13 && g->vy > -40) flap();
}

void fly(float dt) {
  float speed = START_SPEED + g->score * 2;
  if (speed > MAX_SPEED) speed = MAX_SPEED;
  g->world += speed * dt;
  if (g->world >= WORLD) g->world -= WORLD;
  g->vy += GRAVITY * dt; g->y += g->vy * dt;
  if (g->y < TOP) { g->y = TOP; g->vy = 0; }
  bool hit = g->y > FLOOR;
  for (int i = 0; i < CANES; i++) {
    Cane &c = g->canes[i];
    c.x -= speed * dt;
    if (c.x < SX + 16 && c.x + CANE_W > SX - 16 && (g->y - 6 < c.mid - c.gap / 2 || g->y + 7 > c.mid + c.gap / 2)) hit = true;
    if (!c.passed && c.x + CANE_W / 2 < SX) { c.passed = true; g->score++; burst(SX + 10, g->y, 12, true); }
    if (c.x < -CANE_W) { const Cane &last = g->canes[(i + CANES - 1) % CANES]; setCane(c, last.x + SPACING, last.mid); }
  }
  if (hit) crash();
}

void weather(float dt) {
  for (auto &f : g->snow) {
    f.y += f.v * dt; f.x -= (g->mode == OVER ? 5 : f.v) * dt;
    if (f.y > H) { f.y = -2; f.x = rnd(0, W - 1); }
    if (f.x < 0) f.x += W;
  }
  for (auto &b : g->bits) if (b.life > 0) { b.life -= dt; b.vy += 260 * dt; b.x += b.vx * dt; b.y += b.vy * dt; }
}

// ---------- Picture ----------
void rect(int x, int y, int w, int h, uint8_t c) {   // cut off at the edges of the screen
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w > 0) for (int r = y; r < y + h; r++) memset(g->px + r * W + x, c, w);
}

void circle(int x, int y, int r, uint8_t c) {
  for (int dy = -r, dx; dy <= r; dy++) {
    for (dx = r; dx * dx + dy * dy > r * r + r; dx--) {}
    rect(x - dx, y + dy, dx * 2 + 1, 1, c);
  }
}

void rounded(int x, int y, int w, int h, uint8_t c) {
  for (int r = 0; r < h; r++) {
    int edge = r < h - 1 - r ? r : h - 1 - r, in = edge < 2 ? 2 - edge : 0;
    rect(x + in, y + r, w - in * 2, 1, c);
  }
}

void line(int x0, int y0, int x1, int y1, uint8_t c) {
  int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
  for (;;) {
    rect(x0, y0, 1, 1, c);
    if (x0 == x1 && y0 == y1) return;
    int e = err * 2;
    if (e >= dy) { err += dy; x0 += sx; }
    if (e <= dx) { err += dx; y0 += sy; }
  }
}

void text(int y, int size, uint8_t c, const char *s) {       // centred, with a shadow
  const int left = (W - ((int)strlen(s) * 6 - 1) * size) / 2;
  for (int pass = 1; pass >= 0; pass--) {
    int x = left + pass * size;
    for (const char *p = s; *p; p++, x += 6 * size) {
      if (*p == ' ') continue;
      const uint8_t *f = glyph(*p);
      for (int i = 0; i < 35; i++) if (f[i / 7] >> i % 7 & 1) rect(x + i / 7 * size, y + (i % 7 + pass) * size, size, size, pass ? (uint8_t)SHADOW : c);
    }
  }
}

void number(int y, int size, uint8_t c, const char *label, int n) {
  char s[24];
  snprintf(s, sizeof s, "%s%d", label, n);
  text(y, size, c, s);
}

void backdrop() {
  uint8_t *p = g->px;
  const int offFar = g->world * 0.15f, offNear = g->world * 0.4f;
  for (int y = 0; y < H; y++, p += W) {
    memset(p, y < GROUND ? SKY + y / 2 : WHITE, W);
    if (y < 110 || y >= GROUND) continue;            // the hills are all in between
    for (int x = 0; x < W; x++) {
      if (y >= 146 - g->nearHill[(x + offNear) % HILLS]) p[x] = NEAR;
      else if (y >= 128 - g->farHill[(x + offFar) % HILLS]) p[x] = FAR;
    }
  }
  for (int i = 0; i < 40; i++) rect((i * 83 + 17) % W, (i * 47 + 9) % 105, 1, 1, (g->clock / 250 + i) % 9 ? STAR : WHITE);
  circle(262, 36, 19, MOON); circle(255, 31, 4, CRATER); circle(268, 43, 3, CRATER);
}

void cane(int x, int y0, int y1, bool capBelow) {
  for (int y = y0; y < y1; y++) for (int k = 0; k < CANE_W;) {       // slanted stripes
    int phase = (k + y) & 31, run = 16 - (phase & 15);
    if (run > CANE_W - k) run = CANE_W - k;
    rect(x + k, y, run, 1, phase < 16 ? RED : WHITE);
    k += run;
  }
  rect(x + CANE_W - 3, y0, 3, y1 - y0, CANE_EDGE);
  int cap = capBelow ? y1 - 7 : y0;
  rounded(x - 3, cap, CANE_W + 6, 8, WHITE);
  rect(x, cap + 6, CANE_W, 1, CAP_EDGE);
}

void gift(int x, int y) {
  rect(x - 6, y - 5, 12, 11, GIFT);
  rect(x - 1, y - 5, 3, 11, GOLD); rect(x - 6, y - 1, 12, 2, GOLD);
  circle(x - 3, y - 7, 2, GOLD); circle(x + 3, y - 7, 2, GOLD);
}

void sleigh(int x, int y) {
  int t = g->vy / 60, leg = g->mode == OVER ? 0 : g->clock / 90 % 2 ? 2 : -2;
  t = t < -3 ? -3 : t > 4 ? 4 : t;                   // the nose tilts with the speed
  circle(x - 15, y - 5 - t / 2, 6, BROWN);           // sack, Santa
  rect(x - 9, y - 5, 9, 7, RED);
  circle(x - 4, y - 8, 4, SKIN); circle(x - 3, y - 5, 3, WHITE);
  for (int r = 0; r < 8; r++) rect(x - 9, y - 17 + r, r + 1, 1, RED);
  rect(x - 9, y - 11, 10, 2, WHITE); circle(x - 10, y - 16, 2, WHITE);
  rect(x - 2, y - 8, 1, 1, BLACK);
  rounded(x - 21, y - 1, 24, 8, SLEIGH);
  rect(x - 20, y, 22, 1, GOLD); rect(x - 22, y + 9, 27, 1, GOLD);
  line(x + 5, y + 9, x + 7, y + 6, GOLD);
  rect(x - 16, y + 7, 1, 2, GOLD); rect(x - 2, y + 7, 1, 2, GOLD);
  const int rx = x + 18, ry = y + t;                 // reindeer
  line(x + 2, y + 1, rx - 5, ry, GOLD);
  rounded(rx - 7, ry - 3, 14, 7, BROWN);
  line(rx - 5, ry + 3, rx - 5 + leg, ry + 9, DARK); line(rx + 5, ry + 3, rx + 5 - leg, ry + 9, DARK);
  line(rx + 5, ry - 2, rx + 8, ry - 7, BROWN); line(rx + 6, ry - 2, rx + 9, ry - 7, BROWN);
  circle(rx + 10, ry - 7, 3, BROWN);
  line(rx + 8, ry - 10, rx + 5, ry - 15, GOLD); line(rx + 7, ry - 12, rx + 10, ry - 15, GOLD);
  rect(rx + 10, ry - 8, 1, 1, BLACK);
  if (g->clock / 200 % 2) circle(rx + 14, ry - 6, 3, GLOW);
  circle(rx + 14, ry - 6, 2, NOSE);
}

void paint() {
  backdrop();
  for (auto &c : g->canes) {
    int x = c.x;
    cane(x, 0, c.mid - c.gap / 2, true); cane(x, c.mid + c.gap / 2, GROUND, false);
    if (!c.passed) gift(x + CANE_W / 2, c.mid + (int)(3 * sinf(g->clock % 1257 / 200.0f)));
  }
  for (int x = -((int)g->world % 24); x < W; x += 24) rect(x, GROUND + 5, 10, 2, TRACK);
  sleigh(SX, g->y);
  for (auto &b : g->bits) if (b.life > 0) rect(b.x, b.y, 3, 3, b.c);
  for (auto &f : g->snow) rect(f.x, f.y, f.v > 45 ? 2 : 1, f.v > 45 ? 2 : 1, WHITE);
  if (g->mode == READY) {
    text(30, 4, GOLD, "SLEIGH RUN");
    if (g->clock / 500 % 3) text(80, 2, WHITE, "PRESS A TO FLY!");
    number(108, 2, PALE, "BEST ", g->best);
  } else if (g->mode == OVER) {
    text(26, 4, g->newBest ? GOLD : RED, g->newBest ? "NEW RECORD!" : "CRASH!");
    number(70, 3, WHITE, "SCORE ", g->score);
    number(102, 2, PALE, "BEST ", g->best);
    if (g->overFor >= OVER_WAIT) text(130, 2, GOLD, "A TO PLAY AGAIN");
  } else number(8, 4, WHITE, "", g->score);
  if (g->mode == PAUSE) { text(58, 4, WHITE, "PAUSED"); text(101, 2, GOLD, "A TO PLAY"); }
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
  for (int i = 0; i < H / 2; i++) g->pal[SKY + i] = rgb(8 + i * 100 / H, 12 + i * 90 / H, 45 + i * 170 / H);
  for (int i = FAR; i < COLORS; i++) g->pal[i] = rgb(RGB[i - FAR][0], RGB[i - FAR][1], RGB[i - FAR][2]);
  for (int i = 0; i < HILLS; i++) {
    float a = i * 2 * (float)M_PI / HILLS, h = 0.6f * sinf(2 * a) + 0.4f * sinf(5 * a + 1);
    g->farHill[i] = h * 14; g->nearHill[i] = h * 9;
  }
  g->rng = seed;
  g->best = host_kv_get("sleigh_best", 0);
  for (auto &f : g->snow) f = {(float)rnd(0, W - 1), (float)rnd(0, H - 1), (float)rnd(20, 70)};
  reset();
  g->mode = READY; g->dirty = true;
  return true;
}

void pause() {
  if (!g || g->mode != PLAY) return;
  g->mode = PAUSE; g->dirty = true;
  saveBest();                                        // the board may be switched off next
}

bool frame(const Pad &pad, uint32_t ms, Frame *out) {
  if (!g) return false;
  int dt = ms - g->last > (uint32_t)MAX_DT ? MAX_DT : ms - g->last;
  g->last = ms;
  *out = {g->px, W, H, W, g->pal};
  const bool go = pad.pressed & (PAD_A | PAD_START);
  if (g->mode == PLAY && pad.pressed & PAD_START) pause();
  else if (g->mode == PAUSE && go) { g->mode = PLAY; if (pad.pressed & PAD_A) flap(); }     // A also flies, so the sleigh doesn't drop
  else if (g->mode == READY && pad.pressed & (FLY | PAD_START)) newGame();
  else if (g->mode == OVER && g->overFor >= OVER_WAIT && go) newGame();
  else if (g->mode == PLAY && pad.pressed & FLY) flap();
  if (g->mode != PAUSE && dt) {
    const float s = dt / 1000.0f;
    g->clock += dt;
    weather(s);
    if (g->mode == OVER) {
      g->overFor += dt;
      if (g->y < FLOOR) { g->vy += GRAVITY * s; g->y += g->vy * s; if (g->y > FLOOR) g->y = FLOOR; }
    } else {
      if (g->mode == READY) pilot();
      fly(s);
    }
    g->dirty = true;
  }
  if (!g->dirty) return false;
  g->dirty = false;
  paint();
  return true;
}

void state(GameState *s) {
  *s = {"over", 0, 0, 1, 0};
  if (!g) return;
  const char *names[] = {"ready", "play", "pause", "over"};
  const int score = g->mode == READY ? 0 : g->score;
  *s = {names[g->mode], score, score > g->best ? score : g->best, 1, 0};
}
}  // namespace

const GameApi sleighApi = {"sleigh", start, frame, pause, state, stop};
