// Aimed checks through nesApi, same for both cores. aim test game.nes... | aim time game.nes...
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <string>
#include <chrono>
#ifdef OWN
#include "nes/nes.cpp"
#define N g->nes
static void step(uint8_t pad, bool draw) { N.pad = pad; nesStep(draw); }
#else
#include "cpu.cpp"
#include "ppu.cpp"
#include "mapper.cpp"
#include "nes.cpp"
#define N (*g->nes)
static void step(uint8_t pad, bool draw) { nesFrame(N, pad, draw ? g->px : nullptr); }
#endif
typedef std::vector<uint8_t> Rom;
static Rom rom;
extern "C" {
int host_kv_get(const char *, int d) { return d; }
void host_kv_set(const char *, int) {}
const uint8_t *host_rom(uint32_t *len) { *len = rom.size(); return rom.data(); }
int host_save_read(uint8_t *, uint32_t) { return 0; }
void host_save_write(const uint8_t *, uint32_t, uint32_t) {}
}
static char err[80]; static int bad = 0;
static void say(bool ok, const char *what) { printf("%s %s\n", ok ? "ok    " : "FAILED", what); bad += !ok; }
static void open(const Rom &r) { rom = r; if (!nesApi.start(1, err, 80)) { printf("no start: %s\n", err); exit(2); } }
static Rom read(const char *path) { Rom r; FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(2); } int c; while ((c = getc(f)) != EOF) r.push_back(c); fclose(f); return r; }
static uint8_t script(int f) { static uint32_t x; if (!f) x = 7; if (f % 8 == 0) x = x * 1103515245 + 12345; static uint8_t b; if (f % 8 == 0) { b = x >> 16 & 0xF3; if ((b & 0xC0) == 0xC0) b &= 0x3F; if ((b & 0x30) == 0x30) b &= 0xCF; } return f % 100 < 5 && f < 650 ? 8 : b; }
// a game whose every 16 KB bank holds the same code at C000 with its own number in it
static Rom banks(int mapper, int count) {
  Rom r(16 + count * 16384 + 8192, 0xEA); const uint8_t h[16] = {'N', 'E', 'S', 26, (uint8_t)count, 1, (uint8_t)(mapper << 4)}; memcpy(&r[0], h, 16);
  for (int b = 0; b < count; b++) { uint8_t *p = &r[16 + b * 16384]; const uint8_t code[] = {0xA9, (uint8_t)(b + 1), 0x85, 0x10, 0x4C, 4, 0xE0}; memcpy(p + 0x2000, code, 7); p[0x3FFC] = 0; p[0x3FFD] = 0xE0; }
  return r;
}
static Rom polling(bool handlerReads) {
  Rom r = banks(0, 1); uint8_t *p = &r[16 + 0x2000];
  const uint8_t code[] = {0xA9, 0x80, 0x8D, 0, 0x20, 0x2C, 2, 0x20, 0x10, 0xFB, 0xE6, 0x21, 0x4C, 5, 0xE0}, nmi[] = {0xE6, 0x20, 0x2C, 2, 0x20, 0x40}, nmi2[] = {0xE6, 0x20, 0xEA, 0xEA, 0xEA, 0x40};
  memcpy(p, code, sizeof code); memcpy(p + 0x100, handlerReads ? nmi : nmi2, 6); r[16 + 0x3FFA] = 0; r[16 + 0x3FFB] = 0xE1; return r;
}
static void tests(int count, char **path) {
  char t[17], s[120]; Rom ok = banks(0, 1), wrong = ok; wrong[0] = 'X';
  nesHeaderOk(&ok[0], ok.size(), t, err, 80); say(!nesHeaderOk(&wrong[0], wrong.size(), t, err, 80), "a wrong header is refused"); printf("        words: %s\n", err);
  for (int m = 1; m <= 4; m++) for (int k = 2; k <= 6; k++) { if (m == 3) continue; open(banks(m, k)); for (int i = 0; i < 3; i++) step(0, false); snprintf(s, 120, "mapper %d, %d banks: starts in the last (got %d)", m, k, N.ram[0x10]); say(N.ram[0x10] == k, s); nesApi.stop(); }
  for (int h = 0; h < 2; h++) { open(polling(h)); for (int i = 0; i < 600; i++) step(0, false); printf("        polling 0x2002 with NMI on, handler %s it: seen in %d of %d (one byte each)\n", h ? "also reads" : "leaves", N.ram[0x21], N.ram[0x20]); nesApi.stop(); }
  // skipped pictures must not change the game
  for (int i = 0; i < count; i++) { Rom r = read(path[i]); std::vector<uint8_t> a; int first = -1;
    open(r); for (int f = 0; f < 3000; f++) { step(script(f), true); a.insert(a.end(), N.ram, N.ram + 2048); } nesApi.stop();
    open(r); for (int f = 0; f < 3000; f++) { step(script(f), f % 7 == 0); if (first < 0 && memcmp(&a[f * 2048], N.ram, 2048)) first = f; } nesApi.stop();
    const char *n = strrchr(path[i], '/'); snprintf(s, 120, "%s: memory the same drawn or skipped for 3000 frames (first difference %d)", n ? n + 1 : path[i], first); say(first < 0, s); }
  // speed against the clock
  open(read(path[0])); Frame f; uint32_t ms = 1000;
  for (int gap : {4, 10, 16, 17, 20, 25, 33, 40, 50, 66, 80, 100}) { Pad none = {}; for (uint32_t end = ms + 3000; ms < end; ms += gap) nesApi.frame(none, ms, &f); int game = 0, drawn = 0, n = 0; uint32_t last = ms;
    for (uint32_t end = ms + 20000; ms < end; ms += gap) { nesApi.frame(none, ms, &f); if (ms - last >= 1100) { last = ms; game += nesSpeed().game; drawn += nesSpeed().drawn; n++; } }
    snprintf(s, 120, "called every %3d ms: %.1f game fps, %.1f drawn", gap, (double)game / n, (double)drawn / n); say(gap > 80 ? game <= 61 * n : game >= 59 * n && game <= 61 * n, s); }
  // pause and the press that ends it
  GameState st; Pad p = {}; p.held = p.pressed = PAD_START | PAD_SELECT; nesApi.frame(p, ms += 17, &f); nesApi.state(&st); say(!strcmp(st.state, "pause"), "START+SELECT pauses");
  p = {}; nesApi.frame(p, ms += 17, &f); p.held = p.pressed = PAD_START; nesApi.frame(p, ms += 17, &f); nesApi.state(&st); say(!strcmp(st.state, "play") && !(N.pad & 8), "START resumes and is not passed on");
  p.pressed = 0; bool leak = false; for (int i = 0; i < 60; i++) { nesApi.frame(p, ms += 17, &f); leak |= N.pad & 8; } say(!leak, "nor while it stays held");
  p = {}; nesApi.frame(p, ms += 17, &f); p.held = p.pressed = PAD_START; nesApi.frame(p, ms += 17, &f); nesApi.frame(p, ms += 17, &f); say(N.pad & 8, "the next START press is"); nesApi.stop();
  printf("%d failed\n", bad);
}
static double timeOne(const Rom &r, int draw) {
  open(r); for (int f = 0; f < 300; f++) step(script(f), true);
  auto a = std::chrono::steady_clock::now(); for (int f = 300; f < 3300; f++) step(script(f), draw); auto b = std::chrono::steady_clock::now(); nesApi.stop();
  return std::chrono::duration<double, std::micro>(b - a).count() / 3000;
}
int main(int c, char **v) {
  if (c < 3) return 2;
  if (!strcmp(v[1], "test")) { tests(c - 2, v + 2); return bad != 0; }
  for (int i = 2; i < c; i++) { Rom r = read(v[i]); double best[2] = {1e9, 1e9}; for (int k = 0; k < 7; k++) for (int d = 0; d < 2; d++) best[d] = std::min(best[d], timeOne(r, d)); const char *n = strrchr(v[i], '/'); printf("%-16.16s drawn %6.1f  skipped %6.1f us a frame\n", n ? n + 1 : v[i], best[1], best[0]); }
}
