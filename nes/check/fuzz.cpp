// Tries to break one core through nesApi, with the sanitizers on. Built twice by fuzz.sh (-DOWN or not). fuzz [seed] [games]
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <vector>
static int failAt = -1, live = 0;                       // failAt: how many more allocations succeed
static void *myCalloc(size_t a, size_t b) { if (failAt == 0) return nullptr; if (failAt > 0) failAt--; void *p = calloc(a, b); live += p != nullptr; return p; }
static void myFree(void *p) { live -= p != nullptr; free(p); }
#define calloc myCalloc
#define free myFree
#ifdef OWN
#include "nes/nes.cpp"
#define CORE (&g->nes)
#define NES_PAD g->nes.pad
#else
#include "cpu.cpp"
#include "ppu.cpp"
#include "mapper.cpp"
#include "nes.cpp"
#define NES_PAD g->nes->pad
#endif
#undef calloc
#undef free
static std::vector<uint8_t> *rom; static int saves = 0;
extern "C" {
int host_kv_get(const char *, int d) { return d; }
void host_kv_set(const char *, int) {}
const uint8_t *host_rom(uint32_t *len) { *len = rom ? rom->size() : 0; return rom ? rom->data() : nullptr; }
int host_save_read(uint8_t *to, uint32_t n) { for (uint32_t i = 0; i < n; i++) to[i] = rand(); return n; }
void host_save_write(const uint8_t *from, uint32_t n, uint32_t at) { static volatile uint8_t sum; for (uint32_t i = 0; i < n; i++) sum += from[i]; if (at + n > 0x2000) abort(); saves++; }
}
static int bad = 0;
#define CHECK(x) do { if (!(x)) { if (bad++ < 20) printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
static std::vector<uint8_t> make(int prg, int chr, int f6, int f7) {
  std::vector<uint8_t> r(16 + prg * 16384 + chr * 8192); memcpy(r.data(), "NES\x1a", 4); r[4] = prg; r[5] = chr; r[6] = f6; r[7] = f7;
  int kind = rand() % 3;
  for (size_t i = 16; i < r.size();) {                  // 0: noise. 1: no stop codes. 2: also many writes to registers and banks
    if (kind == 2 && rand() % 4 == 0 && i + 5 < r.size()) {
      static const uint16_t AT[] = {0x2000, 0x2001, 0x2003, 0x2004, 0x2005, 0x2006, 0x2007, 0x4014, 0x4015, 0x4016, 0x4017, 0x4010, 0x8000, 0x8001, 0xA000, 0xC000, 0xC001, 0xE000, 0xE001, 0x6000};
      int a = AT[rand() % 20] + (rand() % 3 ? 0 : rand() & 0x1FFF); r[i++] = 0xA9; r[i++] = rand(); r[i++] = rand() % 3 ? 0x8D : 0xAD; r[i++] = a; r[i++] = a >> 8; continue;
    }
    uint8_t v = rand(); if (kind && (v & 0x1F) == 0x12) v = 0xEA; if (kind && (v & 0x9F) == 2) v = 0xEA; r[i++] = v;
  }
  return r;
}
int main(int c, char **v) {
  int seed = c > 1 ? atoi(v[1]) : 1, games = c > 2 ? atoi(v[2]) : 300; srand(seed);
  char title[17], err[80]; Frame f; GameState s; Pad none = {};
  // calls with nothing running
  nesApi.stop(); nesApi.pause(); nesApi.state(&s); CHECK(!nesApi.frame(none, 5, &f)); nesSpeed();
  CHECK(!nesApi.start(1, err, 80)); CHECK(strlen(err) > 10);
  // headers: exact-size buffers, so reading one byte too many stops the program
  int yes = 0;
  for (int i = 0; i < 400000; i++) {
    int n = rand() % 4 ? 16 : rand() % 17; uint8_t *h = (uint8_t *)malloc(n ? n : 1); for (int k = 0; k < n; k++) h[k] = rand() % 3 ? 0 : rand();
    if (n >= 4 && rand() % 8) memcpy(h, "NES\x1a", 4); if (n > 4) h[4] = rand() % 40;
    uint32_t len = n < 16 ? n : rand() % 5 ? rand() % 1200000 : (uint32_t)rand() * 5; memset(err, 1, 80); memset(title, 1, 17); int room = rand() % 80 + 1;
    bool ok = nesHeaderOk(h, len, title, err, room);
    CHECK(memchr(title, 0, 17)); if (!ok) CHECK(memchr(err, 0, room)); CHECK(err[room < 79 ? room : 79] == 1 || room == 80);
    if (ok) { yes++; CHECK(len <= 1048576 && 16u + h[4] * 16384u + h[5] * 8192u <= len && h[4] && !(h[6] & 4) && h[6] >> 4 <= 4); }
    free(h);
  }
  printf("headers: 400000 tried, %d accepted\n", yes);
  // not enough memory, at each allocation
  for (int chr = 0; chr < 2; chr++) for (int k = 0; k < 4; k++) { auto r = make(1, chr, 0, 0); rom = &r; failAt = k; bool ok = nesApi.start(1, err, 80); failAt = -1; if (!ok) { CHECK(strstr(err, "memory")); CHECK(live == 0); CHECK(!nesApi.frame(none, 9, &f)); } else CHECK(k >= 1); nesApi.stop(); CHECK(live == 0); }
  // broken games, mashed pads, jumping clocks, restarts
  int stopped = 0, paused = 0; long frames = 0;
  for (int i = 0; i < games; i++) {
    static const int PRG[] = {1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 31, 32, 48, 63}; int m = rand() % 5, prg = PRG[rand() % 15], chr = rand() % 4 ? 1 << rand() % 5 : rand() % 2 ? 0 : 1 + rand() % 30; if (chr == 0 && rand() % 2) chr = 0;
    while (prg * 2 + chr > 126) prg--;
    auto r = make(prg, chr, m << 4 | (rand() & 11), 0); rom = &r;
    CHECK(nesApi.start(rand(), err, 80));
    uint32_t ms = rand() % 3 ? rand() : 0xFFFFF000u;
    for (int k = rand() % 150; k >= 0; k--) {
      Pad p = {}; p.held = rand(); p.pressed = rand() % 3 ? 0 : rand() & 255; p.tiltOn = rand() & 1; p.tilt = rand(); if (rand() % 30) { p.held &= ~4; p.pressed &= ~4; }
      ms += rand() % 8 ? rand() % 60 : rand() % 5000; if (rand() % 100 == 0) ms -= 50;
      nesApi.frame(p, ms, &f); frames++;
      uint8_t b = NES_PAD; CHECK((b & 0xC0) != 0xC0 && (b & 0x30) != 0x30);
      CHECK(f.w * f.h > 0 && f.h <= 172 && f.outW <= 320); unsigned sum = 0; for (int j = 0; j < f.w * f.h; j++) sum += f.pal[f.px[j]]; if (sum == 12345) puts("");
      if (rand() % 200 == 0) nesApi.pause(); nesApi.state(&s); paused += !strcmp(s.state, "pause");
    }
    stopped += !strcmp(s.state, "over"); if (rand() % 2) { nesApi.stop(); CHECK(live == 0); if (rand() % 2) nesApi.stop(); }
  }
  nesApi.stop(); CHECK(live == 0);
  printf("games: %d, %ld frame calls, %d stopped with words, %d paused calls, %d saves, %d checks failed\n", games, frames, stopped, paused, saves, bad);
  return bad != 0;
}
