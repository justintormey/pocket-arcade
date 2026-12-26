// Host tests for Brickfall: ./tests/bricks/run.sh [folder for pictures]
#include <stdlib.h>
#include <string.h>
int blocks = 0;                                      // heap blocks the game holds
void *countedCalloc(size_t n, size_t size) { blocks++; return calloc(n, size); }
void countedFree(void *p) { blocks -= p != nullptr; free(p); }
#define calloc countedCalloc
#define free countedFree
#include "../../doom/src/bricks/bricks.cpp"
#undef calloc
#undef free
#include <map>
#include <string>
#include <vector>

std::map<std::string, int> kv;
int kvWrites = 0;
int host_kv_get(const char *k, int d) { return kv.count(k) ? kv[k] : d; }
void host_kv_set(const char *k, int v) { kv[k] = v; kvWrites++; }

int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s  ", __LINE__, #c); printf("" __VA_ARGS__); puts(""); } } while (0)

uint32_t now = 0, trueFrames = 0, falseFrames = 0;
Frame out;
std::vector<uint8_t> seen;                           // the last picture that was reported as new
bool tick(uint16_t held = 0, uint16_t pressed = 0, int ms = 30, bool tiltOn = false, int tilt = 0) {
  now += ms;
  bool r = bricksApi.frame({held, pressed, tiltOn, (int8_t)tilt}, now, &out);
  std::vector<uint8_t> px(out.px, out.px + SCR_W * SCR_H);
  CHECK(r == (px != seen), "returned %d", r);        // true exactly when the picture changed
  seen = px;
  (r ? trueFrames : falseFrames)++;
  return r;
}
void tap(uint16_t b) { tick(0, b); }
void wait(int ms) { for (; ms > 0; ms -= 20) tick(0, 0, 20); }
GameState st() { GameState s; bricksApi.state(&s); return s; }
bool is(const char *s) { return !strcmp(st().state, s); }
void begin(uint32_t seed) { char e[64]; now = 0; seen.clear(); CHECK(bricksApi.start(seed, e, sizeof e)); tick(0, 0, 0); }
void give(int kind) { g->next = kind; spawn(); }
void lowHigh(int *lo, int *hi) {
  *lo = 9; *hi = 0;
  for (int i = 0, x, y; i < 4; i++) { cellAt(g->kind, g->rot, i, &x, &y); x += g->x; if (x < *lo) *lo = x; if (x > *hi) *hi = x; }
}

const char *folder = nullptr;
void shot(const char *name) {
  if (!folder) return;
  FILE *f = fopen((std::string(folder) + "/" + name + ".ppm").c_str(), "wb");
  if (!f) { CHECK(f); return; }
  fprintf(f, "P6 %d %d 255\n", out.w, out.h);
  for (int i = 0; i < out.w * out.h; i++) {
    uint16_t c = out.pal[out.px[i]];
    uint8_t p[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)((c >> 5 & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
    fwrite(p, 1, 3, f);
  }
  fclose(f);
}

void testBag() {
  begin(7);
  int worst = 0;
  for (uint32_t seed = 0; seed < 200; seed++) {
    g->rng = seed; g->bagLeft = 0;
    int lastAt[7]; for (int &l : lastAt) l = -1;
    for (int bag = 0; bag < 50; bag++) {
      int mask = 0;
      for (int i = 0; i < 7; i++) {
        int k = draw(), at = bag * 7 + i;
        mask |= 1 << k;
        if (at - lastAt[k] > worst) worst = at - lastAt[k];
        lastAt[k] = at;
      }
      CHECK(mask == 127);
    }
  }
  CHECK(worst <= 13);
  int first[7] = {}, lo = 1e9, hi = 0;
  for (uint32_t seed = 0; seed < 7000; seed++) { g->rng = seed; g->bagLeft = 0; first[draw()]++; }
  for (int n : first) { if (n < lo) lo = n; if (n > hi) hi = n; }
  CHECK(lo > 880 && hi < 1120, "%d..%d", lo, hi);
  printf("bag: longest wait %d pieces; first piece over 7000 seeds %d..%d of 1000 each\n", worst, lo, hi);
}

void testMoves() {
  for (int k = 0; k < 7; k++) for (int r = 0; r < 4; r++) {
    begin(1); give(k);
    for (int i = 0; i < r; i++) tap(PAD_A);
    CHECK(g->rot == (k == 1 ? 0 : r));
    int lo, hi;
    for (int i = 0; i < 10; i++) tick(0, PAD_LEFT, 10);
    lowHigh(&lo, &hi); CHECK(lo == 0, "kind %d turn %d", k, r);
    for (int i = 0; i < 10; i++) tick(0, PAD_RIGHT, 10);
    lowHigh(&lo, &hi); CHECK(hi == 9, "kind %d turn %d", k, r);
    if (k != 1) {                                    // turning always works beside a wall, either way
      int was = g->rot; tap(PAD_A); CHECK(g->rot == ((was + 1) & 3), "kind %d turn %d", k, r);
      was = g->rot; tap(PAD_B); CHECK(g->rot == ((was + 3) & 3), "kind %d turn %d", k, r);
    }
  }
  // A held arrow: one step, a wait, then a steady run.
  begin(1); give(1);
  int x = g->x;
  tick(PAD_LEFT, PAD_LEFT, 10); CHECK(g->x == x - 1);
  for (int i = 0; i < 17; i++) tick(PAD_LEFT, 0, 10);
  CHECK(g->x == x - 1);
  tick(PAD_LEFT, 0, 10); CHECK(g->x == x - 2);
  for (int i = 0; i < 5; i++) tick(PAD_LEFT, 0, 10);
  CHECK(g->x == x - 3);
  // DOWN: a tap is one row, holding is quick but does not jump.
  begin(1); give(2);
  int y = g->y;
  wait(860); CHECK(g->y == y);
  tick(0, PAD_DOWN, 10); CHECK(g->y == y + 1);
  tick(PAD_DOWN, 0, 30); CHECK(g->y <= y + 2);
  y = g->y;
  for (int i = 0; i < 10; i++) tick(PAD_DOWN, 0, 45);
  CHECK(g->y == y + 10, "%d", g->y - y);
  begin(1); give(2); y = g->y; wait(860); tick(PAD_DOWN, 0, 10); CHECK(g->y <= y + 2, "%d", g->y - y);
  // First level: one row in 0.9 s. Fast levels are faster.
  begin(1); give(2); y = g->y; wait(1900); CHECK(g->y == y + 2);
  give(2); g->level = 15; y = g->y; wait(1000); CHECK(g->y == y + 10);
  // UP lands at the shadow and scores the point.
  begin(1); give(1); tap(PAD_UP);
  CHECK(g->well[19][4] && g->well[18][5] && st().score == 1);
  // A landed piece can still be nudged, but not for ever.
  begin(1); give(2);
  while (fits(g->x, g->y + 1, g->rot)) g->y++;
  int t = 0;
  for (; !g->well[19][0] && !g->score && t < 60000; t += 100) tick(0, t / 100 % 2 ? PAD_A : PAD_B, 100);
  CHECK(t < 8000, "%d ms", t);
  printf("landed piece with turns mashed locks after %d ms\n", t);
}

void fillRow(int y, int gap) { for (int x = 0; x < COLS; x++) g->well[y][x] = x == gap ? 0 : 1 + (x + y) % 7; }

void testClears() {
  const int points[] = {0, 10, 30, 60, 100};
  for (int n = 1; n <= 4; n++) for (int level = 1; level <= 3; level += 2) {
    begin(3); g->level = level; g->lines = (level - 1) * ROWS_PER_LEVEL;
    int lines = g->lines;
    for (int y = 20 - n; y < 20; y++) fillRow(y, 9);
    g->well[19 - n][0] = 3;                          // a marker that must come down n rows
    give(0); tap(PAD_A);
    for (int i = 0; i < 9; i++) tap(PAD_RIGHT);
    tap(PAD_UP);
    CHECK(g->fullCount == n);
    CHECK(st().score == 1 + points[n] * level && st().lines == lines + n, "rows %d score %d", n, st().score);
    if (level == 1) for (int s = 0; s < 10; s++) { if (n == 4 && (s == 0 || s == 6)) shot(s ? "clear_open" : "clear_blink"); if (n == 2 && s == 1) shot("clear_two"); tick(0, 0, 40); }
    else wait(400);
    CHECK(!g->fullCount && g->well[19][0] == 3);
    int cells = 0;
    for (auto &r : g->well) for (int c : r) cells += c != 0;
    CHECK(cells == 1 + 4 - n, "rows %d cells %d", n, cells);
    if (n < 4) CHECK(g->well[19][9] == (1 | (n < 3 ? UP << 4 : 0)), "%d", g->well[19][9]);   // no join left to the cleared row
  }
  // Rows that are not next to each other.
  begin(3);
  fillRow(19, 9); fillRow(17, 9); fillRow(18, 9); g->well[18][0] = 0; g->well[16][5] = 7;
  give(0); tap(PAD_A); for (int i = 0; i < 9; i++) tap(PAD_RIGHT);
  tap(PAD_UP); CHECK(g->fullCount == 2); wait(400);
  CHECK(!g->well[19][0] && g->well[19][1] && g->well[18][5] == 7 && !g->well[17][5] && g->well[19][9] == 1 && g->well[18][9] == 1 && !g->well[17][9]);
  // Eight rows make a level.
  begin(3); g->lines = 7; fillRow(19, 9); give(0); tap(PAD_A); for (int i = 0; i < 9; i++) tap(PAD_RIGHT);
  tap(PAD_UP); CHECK(st().level == 2 && st().lines == 8);
  // Presses while rows flash are kept for the next piece.
  tap(PAD_LEFT); tap(PAD_A);
  g->next = 2; while (g->fullCount) tick(0, 0, 20);
  CHECK(g->kind == 2 && g->rot == 1 && g->x == 2, "rot %d x %d", g->rot, g->x);
}

void testTilt() {
  int most = 0;
  for (int k = 0; k < 7; k++) for (int r = 0; r < 4; r++) {
    int lo, hi;
    begin(5); give(k); for (int i = 0; i < r; i++) tap(PAD_A);
    for (int i = 0; i < 12; i++) tick(0, 0, 25, true, -100);
    lowHigh(&lo, &hi); CHECK(lo == 0, "kind %d turn %d", k, r);
    for (int i = 0; i < 12; i++) tick(0, 0, 25, true, 100);
    lowHigh(&lo, &hi); CHECK(hi == 9, "kind %d turn %d", k, r);
    // Every column is reachable, and the way there never goes back.
    int mask = 0, was = 99;
    g->y = 2;
    for (int t = 100; t >= -100; t--) {
      g->fall = 0; tick(0, 0, 25, true, t); tick(0, 0, 25, true, t);
      lowHigh(&lo, &hi); CHECK(lo <= was); was = lo; mask |= 1 << lo;
    }
    CHECK(mask == (1 << (10 - (hi - lo))) - 1, "kind %d turn %d mask %x", k, r, mask);
  }
  // A shaking hand: +-3 around any angle moves the piece at most once.
  for (int mid = -97; mid <= 97; mid++) {
    begin(5); give(2);
    for (int i = 0; i < 12; i++) tick(0, 0, 25, true, mid);
    int x = g->x, moves = 0;
    for (int i = 0; i < 40; i++) { g->fall = 0; tick(0, 0, 25, true, mid + i * 3 % 7 - 3); if (g->x != x) moves++, x = g->x; }
    if (moves > most) most = moves;
  }
  CHECK(most <= 1, "%d", most);
  // A button wins until the phone picks another column.
  begin(5); give(2);
  for (int i = 0; i < 12; i++) tick(0, 0, 25, true, 0);
  int x = g->x;
  tick(0, PAD_LEFT, 25, true, 0); CHECK(g->x == x - 1);
  for (int i = 0; i < 10; i++) tick(0, 0, 25, true, i % 3);
  CHECK(g->x == x - 1);
  for (int i = 0; i < 12; i++) tick(0, 0, 25, true, 100);
  CHECK(g->x == 7);
  printf("tilt: every column reached by all 28 shapes; most moves from a +-3 shake: %d\n", most);
}

void testPauseOver() {
  kv.clear(); begin(9);
  tap(PAD_START); CHECK(is("pause")); shot("pause");
  int x = g->x, y = g->y;
  for (int i = 0; i < 100; i++) tick(PAD_LEFT | PAD_DOWN, PAD_LEFT | PAD_UP | PAD_B, 50);
  CHECK(is("pause") && g->x == x && g->y == y && st().score == 0);
  bricksApi.pause(); CHECK(!tick());
  tap(PAD_A); CHECK(is("play") && g->rot == 0);
  bricksApi.pause(); bricksApi.pause(); CHECK(tick()); CHECK(is("pause"));
  tick(0, 0, 60000); tap(PAD_START); CHECK(is("play") && g->y == y);

  kvWrites = 0;
  for (int i = 0; i < 40 && is("play"); i++) tap(PAD_UP);
  CHECK(is("over"));
  int score = st().score;
  CHECK(score > 0 && kv["bricks_best"] == score && kvWrites == 1, "%d %d %d", score, kv["bricks_best"], kvWrites);
  shot("over_best");
  bricksApi.pause(); CHECK(is("over"));
  tap(PAD_A); CHECK(is("over"));                     // too soon
  wait(800); tap(PAD_A);
  CHECK(is("play") && st().score == 0 && st().lines == 0 && st().level == 1 && st().best == score);
  int cells = 0; for (auto &r : g->well) for (int c : r) cells += c != 0;
  CHECK(cells == 0);
  kv["bricks_best"] = 5000; begin(9);                // a lower score leaves the best alone
  CHECK(st().best == 5000);
  while (is("play")) tap(PAD_UP);
  CHECK(kv["bricks_best"] == 5000 && st().best == 5000); shot("over");
  wait(800); tap(PAD_START); CHECK(is("play"));
  g->score = 6000; bricksApi.stop(); CHECK(kv["bricks_best"] == 6000);   // leaving keeps it too
}

void testStartStop() {
  char e[64];
  for (int i = 0; i < 100; i++) {
    begin(i); for (int j = 0; j < 20; j++) tap(PAD_UP);
    bricksApi.stop(); CHECK(!g && blocks == 0, "%d blocks", blocks);
  }
  bricksApi.stop(); bricksApi.pause();
  Frame f; GameState s; bricksApi.state(&s); CHECK(!bricksApi.frame({}, 0, &f));
  CHECK(bricksApi.start(1, e, 64) && bricksApi.start(2, e, 64));   // start twice frees the first
  CHECK(blocks == 1);
  bricksApi.stop(); CHECK(blocks == 0);
  printf("heap for a game: %zu bytes\n", sizeof(Game));
}

void testRandom() {
  uint32_t r = 12345;
  auto rand = [&] { r ^= r << 13; r ^= r >> 17; return r ^= r << 5; };
  uint16_t held = 0; int games = 0, tilt = 0; bool tiltOn = false, wasOver = false;
  begin(77);
  for (int i = 0; i < 300000; i++) {
    uint16_t pressed = 0;
    if (rand() % 6 == 0) { uint16_t b = 1 << rand() % 8; if (b != PAD_UP || rand() % 4 == 0) { held ^= b; pressed = held & b; } }
    if (rand() % 20 == 0) pressed |= rand() & 0xFF;
    if (rand() % 500 == 0) tiltOn = !tiltOn;
    tilt = (int8_t)rand();
    if (rand() % 1000 == 0) bricksApi.pause();
    tick(held, pressed, rand() % 200 ? rand() % 60 : rand() % 5000, tiltOn, tilt);
    if (g->mode == PLAY && !g->fullCount) CHECK(fits(g->x, g->y, g->rot));
    bool over = is("over"); games += over && !wasOver; wasOver = over;
  }
  CHECK(games > 50);
  printf("random: 300000 frames, %d games over, best %d\n", games, st().best);
  bricksApi.stop();
}

// A careful player that only uses the pad: shows that a real game works, and gives natural pictures.
void testPlayer() {
  kv.clear(); begin(2026);
  int pieces = 0, most = 0;
  while (is("play") && pieces < 1500) {
    if (g->fullCount) { if (g->fullCount > most) most = g->fullCount; tick(); continue; }
    int bestCost = 1e9, bx = 0, br = 0;
    for (int rot = 0; rot < 4; rot++) for (int x = -2; x < 10; x++) {
      int y = 1; if (!fits(x, y, rot)) continue;
      while (fits(x, y + 1, rot)) y++;
      uint8_t w[ROWS][COLS]; memcpy(w, g->well, sizeof w);
      for (int i = 0, cx, cy; i < 4; i++) { cellAt(g->kind, rot, i, &cx, &cy); w[y + cy][x + cx] = 1; }
      int full = 0, cost = 0, before = 0;
      for (auto &row : w) full += !memchr(row, 0, COLS);
      for (int c = 0; c < COLS; c++) {
        int top = 0; while (top < ROWS && !w[top][c]) top++;
        for (int q = top; q < ROWS; q++) cost += w[q][c] ? 0 : 36;
        cost += (ROWS - top) * 51; if (c) cost += abs(top - before) * 18;
        before = top;
      }
      cost -= full * 76 * 10;
      if (cost < bestCost) { bestCost = cost; bx = x; br = rot; }
    }
    tick(0, PAD_DOWN, 5);
    for (int i = 0; g->rot != br && i < 4; i++) tick(0, PAD_A, 5);
    for (int i = 0; g->x != bx && i < 12; i++) tick(0, g->x < bx ? PAD_RIGHT : PAD_LEFT, 5);
    if (pieces == 25) { wait(4000); shot("play_level1"); }
    if (pieces == 400) shot("play_later");
    if (pieces < 14) shot(("piece_" + std::to_string(g->kind)).c_str());
    tick(0, PAD_UP, 5); pieces++;
  }
  GameState s = st();
  printf("player: %d pieces, score %d, rows %d, level %d, most rows at once %d, %s\n", pieces, s.score, s.lines, s.level, most, s.state);
  CHECK(s.lines > 300);
  g->score = g->best = MAX_SCORE - 1; g->newBest = false; addScore(50); g->dirty = true; tick();
  CHECK(st().score == MAX_SCORE); shot("widest");
  bricksApi.stop();
}

int main(int argc, char **argv) {
  if (argc > 1) folder = argv[1];
  testBag(); testMoves(); testClears(); testTilt(); testPauseOver(); testStartStop(); testPlayer(); testRandom();
  printf("%d checks, %d failed; frames drawn %u, unchanged %u\n", checks, fails, trueFrames, falseFrames);
  return fails != 0;
}
