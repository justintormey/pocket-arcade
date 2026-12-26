// Host tests for Sleigh Run: ./tests/sleigh/run.sh [folder for pictures]
#include <stdlib.h>
#include <string.h>
int blocks = 0; bool noMemory = false;               // heap blocks the game holds
void *countedCalloc(size_t n, size_t size) { if (noMemory) return nullptr; blocks++; return calloc(n, size); }
void countedFree(void *p) { blocks -= p != nullptr; free(p); }
#define calloc countedCalloc
#define free countedFree
#include "../../doom/src/sleigh/sleigh.cpp"
#undef calloc
#undef free
#include <map>
#include <string>

std::map<std::string, int> kv;
int kvWrites = 0;
int host_kv_get(const char *k, int d) { return kv.count(k) ? kv[k] : d; }
void host_kv_set(const char *k, int v) { kv[k] = v; kvWrites++; }

int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s  ", __LINE__, #c); printf("" __VA_ARGS__); puts(""); } } while (0)

uint32_t now = 0;
Frame out;
bool tick(uint16_t pressed = 0, int ms = 20) { now += ms; return sleighApi.frame({pressed, pressed, false, 0}, now, &out); }
void wait(int ms) { for (; ms > 0; ms -= 20) tick(); }
GameState st() { GameState s; sleighApi.state(&s); return s; }
bool is(const char *s) { return !strcmp(st().state, s); }
void begin(uint32_t seed) { char e[64]; now = 0; CHECK(sleighApi.start(seed, e, sizeof e)); tick(0, 0); }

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

bool autoTick(int ms = 20) {                         // plays like the title's pilot, but through the buttons
  const Cane *next = nullptr;
  for (auto &c : g->canes) if (c.x + CANE_W >= SX - 16 && (!next || c.x < next->x)) next = &c;
  return tick(g->y > next->mid + 13 && g->vy > -40 ? PAD_A : 0, ms);
}

void testTitle() {
  kv.clear(); kvWrites = 0;
  begin(1); CHECK(is("ready")); CHECK(out.w == 320 && out.h == 172 && out.outW == 320);
  shot("title");
  wait(60000);                                       // flies itself, scores nothing
  CHECK(is("ready") && st().score == 0 && st().best == 0 && !kvWrites);
  sleighApi.pause(); CHECK(is("ready"));
  for (uint16_t b : {PAD_B, PAD_UP, PAD_START, PAD_A}) { begin(2); tick(b); CHECK(is("play"), "button %d", b); }
  begin(2); tick(PAD_LEFT | PAD_DOWN | PAD_SELECT); CHECK(is("ready"));
}

void testCrash() {
  begin(3); tick(PAD_A);
  wait(3000); CHECK(is("over") && st().score == 0);
  begin(3); tick(PAD_A);
  while (is("play")) tick();
  tick(PAD_A); CHECK(is("over"));                    // too soon
  wait(OVER_WAIT + 40); CHECK(g->y == FLOOR);
  shot("over");
  tick(PAD_UP); CHECK(is("over"));
  tick(PAD_START); CHECK(is("play") && st().score == 0);
  for (int i = 0; i < 400 && is("play"); i++) tick(PAD_A);     // against the ceiling
  CHECK(g->y >= TOP);
}

void testCanesHit() {
  begin(4); tick(PAD_A);
  Cane &c = g->canes[0];
  for (int side : {-1, 1}) {
    g->mode = PLAY; g->vy = 0; c.x = SX; c.mid = 80; c.gap = 60; c.passed = true;
    g->y = 80; tick(0, 1); CHECK(is("play"));
    g->y = 80 + side * 32; tick(0, 1); CHECK(is("over"), "side %d", side);
  }
}

void testPlay() {
  kv.clear();
  int most = 0;
  for (uint32_t seed = 0; seed < 20; seed++) {
    begin(seed); tick(PAD_A);
    int score = 0;
    for (int i = 0; i < 20000 && is("play"); i++) {
      autoTick(10 + (i + seed) % 25);
      CHECK(st().score == score || st().score == score + 1); score = st().score;
      CHECK(st().best >= score);
      for (auto &c : g->canes) CHECK(c.gap >= MIN_GAP && c.gap <= START_GAP && c.mid - c.gap / 2 >= 14 && c.mid + c.gap / 2 <= GROUND - 12);
      if (seed == 1 && score == 6 && g->canes[0].x > 150) shot("play");
    }
    if (score > most) most = score;
  }
  CHECK(most > 60, "%d", most);                      // reachable at top speed and the smallest gap
  printf("best autopilot score %d\n", most);
  sleighApi.stop(); CHECK(kv["sleigh_best"] == most, "%d %d", kv["sleigh_best"], most);
}

void testPauseAndBest() {
  kv = {{"sleigh_best", 2}};
  begin(5); CHECK(st().best == 2); tick(PAD_A);
  while (st().score < 4 && is("play")) autoTick();
  CHECK(is("play") && st().best == 4 && kv["sleigh_best"] == 2);
  sleighApi.pause(); CHECK(is("pause") && kv["sleigh_best"] == 4);
  CHECK(tick()); shot("paused");
  std::string before((char *)out.px, W * H);
  for (int i = 0; i < 50; i++) CHECK(!tick(0, 1000));          // a still picture costs nothing
  CHECK(before == std::string((char *)out.px, W * H));
  float y = g->y; tick(PAD_A, 60000); CHECK(is("play") && fabsf(g->y - y) < 10);     // no jump after a long wait
  tick(PAD_START); CHECK(is("pause")); tick(PAD_START); CHECK(is("play"));
  while (is("play")) tick();
  tick(); CHECK(g->newBest || st().score == 4);
}

void testLimits() {
  begin(6); tick(PAD_A);
  g->score = 1000000; g->best = 2000000; g->world = WORLD - 1;
  for (int i = 0; i < 200; i++) { g->mode = PLAY; g->y = 80; tick(); }     // big numbers, the seam of the world
  CHECK(g->world < WORLD);
  char e[64] = "";
  for (int i = 0; i < 5; i++) begin(i);
  CHECK(blocks == 1); sleighApi.stop(); sleighApi.stop(); CHECK(blocks == 0);
  CHECK(is("over")); sleighApi.pause(); CHECK(!tick());
  noMemory = true; CHECK(!sleighApi.start(1, e, sizeof e) && *e); noMemory = false;
}

int main(int argc, char **argv) {
  if (argc > 1) folder = argv[1];
  testTitle(); testCrash(); testCanesHit(); testPlay(); testPauseAndBest(); testLimits();
  printf("sleigh: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
