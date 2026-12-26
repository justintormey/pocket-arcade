// Host tests for gbApi. Built and run by run.sh.
#include <stdarg.h>
#include <stdlib.h>
#include <time.h>
#include <algorithm>
#include <string>
#include <vector>
int allowed = -1, live = 0;                          // how many more allocations may work; how many are held
void *countedMalloc(size_t n) { if (!allowed) return nullptr; if (allowed > 0) allowed--; live++; return malloc(n); }
void *countedCalloc(size_t a, size_t b) { void *p = countedMalloc(a * b); if (p) memset(p, 0, a * b); return p; }
void countedFree(void *p) { if (p) live--; free(p); }
#include <string.h>
#define malloc countedMalloc
#define calloc countedCalloc
#define free countedFree
#include "../../doom/src/gb/gb.cpp"
#undef malloc
#undef calloc
#undef free
#include "snap.h"

typedef std::vector<uint8_t> Bytes;
int fails = 0, checks = 0;
#define CHECK(x, ...) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s  ", __LINE__, #x); printf("" __VA_ARGS__); puts(""); } } while (0)

// ---------- The board, faked ----------
uint8_t *romNow = nullptr; uint32_t romLen = 0;      // exactly as long as the file, so the sanitizer sees any read past it
Bytes saved;
struct Write { uint32_t n, at, ms; };
std::vector<Write> writes;
uint32_t now = 0;
bool flashBroken = false; int tries = 0;
extern "C" {
int host_kv_get(const char *, int d) { return d; }
void host_kv_set(const char *, int) {}
const uint8_t *host_rom(uint32_t *len) { *len = romLen; return romNow; }
int host_save_read(uint8_t *to, uint32_t n) { if (saved.empty()) saved.resize(32768, 0xFF); memcpy(to, saved.data(), n); return n; }
void host_save_write(const uint8_t *from, uint32_t n, uint32_t at) {
  tries++; if (flashBroken) return;
  if (at + n > saved.size()) { puts("FAIL: write past the save place"); exit(1); }
  memcpy(&saved[at], from, n); writes.push_back({n, at, now});
}
bool host_save_ok() { return !flashBroken; }
}
std::string dir, pics;
Bytes load(const char *name) {
  FILE *f = fopen((dir + "/" + name).c_str(), "rb");
  if (!f) { printf("no %s\n", name); exit(1); }
  Bytes b(2 << 20); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f);
  return b;
}
void insert(const Bytes &b) { free(romNow); romNow = b.empty() ? nullptr : (uint8_t *)malloc(b.size()); if (romNow) memcpy(romNow, b.data(), b.size()); romLen = b.size(); }
char err[64];
Frame f;
bool launch(const Bytes &b) { gbApi.stop(); insert(b); err[0] = 0; now = 0; writes.clear(); return gbApi.start(1, err, sizeof err); }
int drawn = 0;
bool tick(uint16_t held = 0, uint16_t pressed = 0, uint32_t ms = 17) { now += ms; bool d = gbApi.frame({held, pressed, false, 0}, now, &f); drawn += d; return d; }
void play(uint32_t ms, uint16_t held = 0) { for (uint32_t end = now + ms; now < end;) tick(held); }
std::string mode() { GameState s; gbApi.state(&s); return s.state; }
uint8_t mem(int a) { return g->gb.wram[a - 0xC000]; }
void picture(const char *name) {
  if (pics.empty()) return;
  FILE *o = fopen((pics + "/" + name + ".ppm").c_str(), "wb");
  fprintf(o, "P6 %d %d 255\n", f.w, f.h);
  for (int i = 0; i < f.w * f.h; i++) { uint16_t c = f.pal[f.px[i]]; fputc((c >> 11) * 255 / 31, o); fputc((c >> 5 & 63) * 255 / 63, o); fputc((c & 31) * 255 / 31, o); }
  fclose(o);
}
int count(int color) { int n = 0; for (int i = 0; i < f.w * f.h; i++) n += f.px[i] == color; return n; }

// ---------- Tests ----------
void headers() {
  Bytes good = load("scroll.gb");
  char title[17], e[64];
  auto why = [&](Bytes b, uint32_t len) -> std::string { e[0] = 0; return gbHeaderOk(b.data(), len, title, e, sizeof e) ? "ok" : e; };
  auto with = [&](int at, uint8_t v) { Bytes b = good; b[at] = v; uint8_t s = 0; for (int i = 0x134; i < 0x14D; i++) s = s - b[i] - 1; b[0x14D] = s; return b; };
  CHECK(why(good, good.size()) == "ok"); CHECK(!strcmp(title, "SCROLL"), "%s", title);
  CHECK(why(good, 0x14F) == "This is not a Game Boy or NES game."); CHECK(why(good, 0) == "This is not a Game Boy or NES game.");
  Bytes b = good; b[0x134]++; CHECK(why(b, b.size()) == "This is not a Game Boy or NES game.");
  b = good; b[0x104] = 0; CHECK(why(b, b.size()) == "This is not a Game Boy or NES game.");
  CHECK(why(good, 32767) == "Part of this file is missing.");
  CHECK(why(with(0x143, 0xC0), 32768) == "This game needs a Game Boy Color."); CHECK(why(with(0x143, 0x80), 32768) == "ok");
  CHECK(why(with(0x147, 0x22), 32768) == "This game needs a special cartridge that will not work here.");
  CHECK(why(with(0x147, 0xFF), 32768) == "This game needs a special cartridge that will not work here.");
  CHECK(why(with(0x148, 6), 2097152) == "This game is too big. The limit is 1 MB."); CHECK(why(with(0x148, 200), 32768) == "This is not a Game Boy or NES game.");
  CHECK(why(with(0x149, 4), 32768) == "This game saves too much to fit here."); CHECK(why(with(0x134, '"'), 32768) == "ok"); CHECK(!strchr(title, '"'));
  for (int i = 0; i < 16; i++) b[0x134 + i] = 'A';
  b[0x104] = 0xCE; uint8_t s = 0; for (int i = 0x134; i < 0x14D; i++) s = s - b[i] - 1; b[0x14D] = s;
  CHECK(why(b, b.size()) == "ok"); CHECK(strlen(title) == 16, "%zu", strlen(title));
  CHECK(!gbHeaderOk(good.data(), 3, title, nullptr, 0)); char tiny[5]; CHECK(!gbHeaderOk(good.data(), 3, title, tiny, 5)); CHECK(!strcmp(tiny, "This"));

  CHECK(!launch({})); CHECK(strstr(err, "No game"), "%s", err);
  for (uint32_t n : {1u, 335u, 336u, 1000u, 16384u, 32767u}) { Bytes c(good.begin(), good.begin() + n); CHECK(!launch(c), "cut to %u", n); CHECK(err[0]); }
  CHECK(live == 0);
  CHECK(!gbApi.frame({0, 0, false, 0}, 5, &f)); gbApi.pause(); gbApi.stop(); CHECK(mode() == "over");
}

void scroll() {
  CHECK(launch(load("scroll.gb")), "%s", err);
  CHECK(tick(0, 0, 1), "first call must draw"); CHECK(f.w == 160 && f.h == 144 && f.outW == 190);
  play(500); CHECK(mode() == "play");
  int x = mem(0xC001), y = mem(0xC002), slide = mem(0xC003);
  picture("scroll");
  // the ground: every pixel worked out here, apart from the ball
  auto tile = [](int m, int px, int py) { int t = g->gb.vram[m + (py >> 3 & 31) * 32 + (px >> 3 & 31)] * 16 + (py & 7) * 2, b = 7 - (px & 7); return (g->gb.vram[t] >> b & 1) | (g->gb.vram[t + 1] >> b & 1) << 1; };
  int bad[3] = {99999, 99999, 99999};
  for (int s = 0; s < 3; s++) {                      // the picture is of this slide or one just before
    int n = 0, sl = slide - s;
    for (int j = 0; j < 144; j++) for (int i = 0; i < 160; i++) {
      if (i >= x - 9 && i <= x + 1 && j >= y - 17 && j <= y - 7) continue;
      if (j >= 70 && j <= 74) continue;
      n += f.px[j * 160 + i] != (j < 128 ? tile(0x1800, i + (j < 72 ? sl : sl * 2), j) : tile(0x1C00, i, j - 128));
    }
    bad[s] = n;
  }
  CHECK(bad[0] == 0 || bad[1] == 0 || bad[2] == 0, "wrong pixels %d %d %d", bad[0], bad[1], bad[2]);
  CHECK(bad[0] != 0 || bad[1] != 0);                 // so the check above can fail
  // each button, one at a time
  for (int b = 0; b < 8; b++) { play(100, 1 << b); CHECK(mem(0xC004) == 1 << b, "%02x for %02x", mem(0xC004), 1 << b); play(100); CHECK(mem(0xC004) == 0); }
  int x0 = mem(0xC001), y0 = mem(0xC002);
  play(500, PAD_RIGHT | PAD_DOWN); play(50);
  int dx = mem(0xC001) - x0, dy = mem(0xC002) - y0;
  CHECK(dx >= 28 && dx <= 32 && dy == dx, "%d %d", dx, dy);
  // a tap that is over before the board looks
  x0 = mem(0xC001); tick(0, PAD_LEFT); play(200); CHECK(x0 - mem(0xC001) == 2, "%d", x0 - mem(0xC001));
  play(100, PAD_A | PAD_UP); picture("scroll_buttons");
}

void pausing() {
  launch(load("scroll.gb")); play(300);
  tick(PAD_START, PAD_START); tick(PAD_START | PAD_SELECT, PAD_SELECT); CHECK(mode() == "pause");
  CHECK(count(TEXT) > 200, "%d", count(TEXT)); picture("paused");
  int n = mem(0xC005); drawn = 0; play(3000, PAD_START | PAD_SELECT); CHECK(drawn == 0 && mem(0xC005) == n && gbSpeed().game == 0);
  gbApi.pause(); gbApi.pause(); CHECK(!tick());
  tick(PAD_UP, PAD_UP); CHECK(mode() == "pause");
  for (uint16_t key : {PAD_START, PAD_A}) {
    gbApi.pause(); CHECK(mode() == "pause"); tick();
    n = mem(0xC005); CHECK(tick(key, key)); CHECK(mode() == "play"); CHECK(count(TEXT) == 0);
    CHECK((uint8_t)(mem(0xC005) - n) <= 1);
    int seen = 0; for (int i = 0; i < 20; i++) { tick(key); seen |= mem(0xC004); }
    CHECK(!seen, "game saw %02x", seen);             // still held: hidden
    for (int i = 0; i < 5; i++) tick();
    for (int i = 0; i < 5; i++) tick(key, i ? 0 : key);
    CHECK(mem(0xC004) == key, "%02x", mem(0xC004));  // pressed again: seen
    play(100);
  }
  tick(PAD_START | PAD_SELECT, PAD_START | PAD_SELECT); CHECK(mode() == "pause"); tick();
  tick(PAD_START, PAD_START); tick(PAD_START | PAD_SELECT, PAD_SELECT); CHECK(mode() == "play", "resume with both must not pause again");
  gbApi.pause(); gbApi.stop(); CHECK(live == 0);
}

void busy() {
  CHECK(launch(load("heavy.gb"))); play(1000); picture("heavy");
  int balls = 0; for (int i = 0; i < 40; i++) balls += g->gb.oam[i * 4] >= 40 && g->gb.oam[i * 4] < 120;
  CHECK(balls == 40, "%d", balls);
  uint8_t w = mem(0xC010), t = mem(0xC011); play(500); CHECK(mem(0xC010) != w); CHECK(mem(0xC011) != t);
}

// The clock: right speed at any rate of calls, never fast, no rush after a gap.
void speed() {
  for (uint32_t step : {1u, 5u, 16u, 17u, 33u, 50u}) {
    launch(load("heavy.gb")); drawn = 0;
    while (now < 10000) tick(0, 0, step);
    int got = gbSpeed().game;
    CHECK(got >= 59 && got <= 61, "step %u: %d a second", step, got);
    printf("  calls every %2u ms: %d game frames, %d drawn a second\n", step, got, gbSpeed().drawn);
  }
  launch(load("scroll.gb")); int f0 = 0, total = 0;
  play(1000); for (int i = 0; i < 600; i++) { f0 = mem(0xC005); tick(0, 0, 100); total += (uint8_t)(mem(0xC005) - f0); }
  CHECK(total >= 5 * 600 - 5 && total <= 5 * 600 + 5, "%d", total);                     // 100 ms is 6 frames; at most 5 are played
  f0 = mem(0xC005); tick(0, 0, 60000); CHECK((uint8_t)(mem(0xC005) - f0) <= 5);
  // every step is odd, so a thing that blinks every other frame is seen
  int odd = 0, all = 0; for (int i = 0; i < 100; i++) { f0 = mem(0xC005); if (tick(0, 0, 34)) { all++; odd += (mem(0xC005) - f0) & 1; } }
  CHECK(all > 90 && odd == all, "%d of %d", odd, all);
}

void bankSwitching() {
  launch(load("banks.gb")); play(3000); CHECK(mem(0xC021) == 0, "%d wrong", mem(0xC021)); CHECK(mem(0xC022) > 5);
  picture("banks"); int most = 0; for (int i = 0; i < 200; i++) { tick(); if (mem(0xC020) > most) most = mem(0xC020); }
  CHECK(most == 62, "%d", most);
  launch(load("banks5.gb")); play(3000); most = 0; for (int i = 0; i < 200; i++) { tick(); CHECK(mem(0xC021) == 0); if (mem(0xC020) > most) most = mem(0xC020); }
  CHECK(most == 7, "%d", most);
}

void saves() {
  struct { const char *rom; uint32_t size; } all[] = {{"save.gb", 8192}, {"save32.gb", 32768}, {"save2.gb", 512}};
  for (auto &a : all) {
    gbApi.stop(); saved.clear();
    CHECK(launch(load(a.rom)), "%s", err); play(300); CHECK(mem(0xC030) == 0 && mem(0xC031) == 0x55, "%02x %02x", mem(0xC030), mem(0xC031));
    CHECK(g->ramSize == a.size); CHECK(writes.empty(), "too early");
    play(2000); size_t first = writes.size(); CHECK(first >= 1, "%s", a.rom);
    for (auto &w : writes) CHECK(w.n <= 4096 && w.at % 4096 == 0 && w.at + w.n <= a.size && w.ms > 1000);
    for (size_t i = 1; i < first; i++) CHECK(writes[i].ms > writes[i - 1].ms, "one piece at a time");
    play(5000); CHECK(writes.size() == first, "nothing changed, nothing written");
    for (int i = 0; i < 5; i++) { play(100, PAD_A); play(100); }                          // busy: no write until it is quiet
    CHECK(mem(0xC030) == 5); CHECK(writes.size() == first);
    uint32_t quiet = now; play(3000); CHECK(writes.size() == first + 1); CHECK(writes.back().ms - quiet > 700 && writes.back().ms - quiet < 1200, "%u", writes.back().ms - quiet);
    play(100, PAD_A); play(60); gbApi.pause(); CHECK(writes.size() == first + 2); gbApi.pause(); CHECK(writes.size() == first + 2);
    tick(); tick(PAD_START, PAD_START); play(100); play(100, PAD_A); play(60); gbApi.stop(); CHECK(writes.size() == first + 3);
    CHECK(launch(load(a.rom))); play(300); CHECK(mem(0xC030) == 7 && mem(0xC031) == 0x55, "%s kept %d", a.rom, mem(0xC030));
    picture("save");
  }
  Bytes b = load("save.gb"); b[0x147] = 2; b[0x14D] += 1;                                 // the same without a battery
  gbApi.stop(); saved.clear(); CHECK(launch(b), "%s", err); play(300, PAD_A); play(3000); gbApi.stop(); CHECK(writes.empty());
}

// A game that uses its cartridge RAM all the time must still be saved while it is played, every part of it.
void neverQuiet() {
  gbApi.stop(); saved.clear(); launch(load("save32.gb")); play(5000); writes.clear();
  uint32_t from = now; int most = 0;
  for (int i = 0; now < from + 70000; i++) {
    for (int b = 0; b < 8; b++) ramWrite(&g->gb, b * 4096 + 9, i);
    size_t n = writes.size(); tick(); most = std::max(most, (int)(writes.size() - n));
  }
  int per[8] = {}; for (auto &w : writes) per[w.at / 4096]++;
  for (int b = 0; b < 8; b++) CHECK(per[b] == 3, "block %d saved %d times in 70 s", b, per[b]);
  CHECK(most == 1, "%d", most);
  CHECK(!writes.empty() && writes[0].ms - from < 20100, "first save too late");
  gbApi.stop();
}

// A save that did not work is tried again, gently, and never for ever.
void failedSave() {
  gbApi.stop(); saved.clear(); flashBroken = true; tries = 0;
  launch(load("save32.gb")); play(5000); CHECK(tries >= 2 && tries <= 5, "%d", tries); CHECK(writes.empty());
  flashBroken = false; play(3000); CHECK(writes.size() == 4, "%zu", writes.size()); CHECK(saved.size() == 32768 && !memcmp(saved.data(), g->ram, 32768));
  flashBroken = true; play(100, PAD_A); gbApi.pause(); CHECK(mode() == "pause"); flashBroken = false; gbApi.stop(); CHECK(writes.size() == 5, "%zu", writes.size());
  CHECK(launch(load("save32.gb"))); play(300); CHECK(mem(0xC030) == 1, "%d", mem(0xC030));
  play(100, PAD_A); flashBroken = true; tries = 0; gbApi.stop(); CHECK(tries == 1); CHECK(live == 0); flashBroken = false;
}

void faults() {
  launch(load("crash.gb")); play(900); CHECK(mode() == "play"); play(500); CHECK(mode() == "over"); CHECK(count(TEXT) > 200); picture("stopped");
  drawn = 0; play(500, PAD_START); gbApi.pause(); play(100, PAD_A); CHECK(drawn == 0 && mode() == "over"); gbApi.stop();
  launch(load("sleep.gb")); play(3000); CHECK(mode() == "play" && mem(0xC040) == 0); CHECK(gbSpeed().game >= 59, "%d", gbSpeed().game);
  Bytes b = load("sleep.gb"); const uint8_t blink[] = {0x3E, 0x91, 0xE0, 0x40, 0x06, 0xC0, 0x05, 0x20, 0xFD, 0xAF, 0xE0, 0x40, 0x18, 0xF2};
  memcpy(&b[0x150], blink, sizeof blink);                                                  // turns the screen off and on for ever
  clock_t t = clock(); launch(b); play(1000); CHECK(mode() == "play"); CHECK(clock() - t < 5 * CLOCKS_PER_SEC);
  for (int n = 0; n < 2; n++) { allowed = n; CHECK(!launch(load("save32.gb"))); CHECK(strstr(err, "memory"), "%s", err); CHECK(live == 0); allowed = -1; }
  CHECK(launch(load("save32.gb"))); CHECK(live == 2); CHECK(launch(load("scroll.gb"))); CHECK(live == 1); gbApi.stop(); CHECK(live == 0);
}

// ---------- Ours against the untouched one ----------
gb_s ours; uint8_t oursRam[32768]; bool oursBad;
uint8_t oursRead(gb_s *, const uint_fast32_t a) { return oursRam[a & 32767]; }
void oursWrite(gb_s *, const uint_fast32_t a, const uint8_t v) { oursRam[a & 32767] = v; }
void oursError(gb_s *, const gb_error_e, const uint16_t) { oursBad = true; }
uint32_t seed = 12345;
uint32_t rnd() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
Snap a, b;
void oursStart(const uint8_t *rom) { memset(&ours, 0, sizeof ours); memset(oursRam, 0xFF, sizeof oursRam); memset(b.fb, 0, sizeof b.fb); ours.rom = rom; oursBad = false; gb_init(&ours, oursRead, oursWrite, oursError, nullptr); }
int cutShort;      // random programs that ours stopped after two frames of time
// frames alike before the first difference, or -1 if there was none
int compare(const uint8_t *rom, int frames, const char *name, bool random = false) {
  refStart(rom); oursStart(rom);
  for (int i = 0; i < frames; i++) {
    uint8_t joy = i % 20 < 10 ? 0xFF : ~rnd();
    ours.direct.joypad = joy; ours.fb = b.fb;
    bool ok = refFrame(joy, &a); gb_run_frame(&ours); TAKE_SNAP(&b, ours);
    if (!ok || oursBad) { if (ok == oursBad) return i; return -1; }
    if (random && (a.halt || b.halt)) return -1;      // ours sleeps on purpose where the other one wakes
    if (random && ours.counter.frame >= 2 * LCD_FRAME_CYCLES) { cutShort++; return -1; }   // on purpose: it kept turning the screen off and on
    if (memcmp(&a, &b, sizeof a)) {
      if (name) {
        printf("  %s frame %d: pc %04x %04x sp %04x %04x af %04x %04x halt %d %d", name, i, a.pc, b.pc, a.sp, b.sp, a.af, b.af, a.halt, b.halt);
        for (int j = 0; j < 256; j++) if (a.io[j] != b.io[j]) printf(" io%02x %02x %02x", j, a.io[j], b.io[j]);
        int n = 0; for (int j = 0; j < 23040; j++) n += a.fb[j] != b.fb[j]; printf(" pixels %d\n", n);
      }
      return i;
    }
  }
  return -1;
}
void same() {
  for (const char *n : {"scroll.gb", "heavy.gb", "banks.gb", "banks5.gb", "save.gb", "save32.gb", "crash.gb"}) { Bytes r = load(n); int at = compare(r.data(), 1500, n); CHECK(at < 0, "%s differs at frame %d", n, at); }
  // Random programs. Bad instructions become NOP or they would all end at once; HALT too, as ours differs there on purpose.
  // Half of them also start the timer and are full of reads and writes of the timer, the screen and the ROM bank (kind 5).
  Bytes base = load("save32.gb"); base.resize(131072); base[0x148] = 2; base[0x14D] -= 2;
  const uint8_t reads[] = {0x04, 0x05, 0x0F, 0x41, 0x44}, writes[] = {0x04, 0x05, 0x06, 0x07, 0x0F, 0x40, 0x41, 0x42, 0x43, 0x45, 0x46, 0x47, 0x4A, 0x4B, 0xFF};
  int alike = 0; long screens = 0;
  for (int i = 0; i < 400; i++) {
    seed = i * 7919 + 1; Bytes r = base;
    for (size_t j = 0x150; j < r.size(); j++) { uint8_t v = rnd(); if (strchr("\x76\xD3\xDB\xDD\xE3\xE4\xEB\xEC\xED\xF4\xFC\xFD", v)) v = 0; r[j] = v; }
    if (i % 2) {
      const uint8_t first[] = {0x3E, (uint8_t)(4 + rnd() % 4), 0xE0, 0x07, 0x3E, 0x05, 0xE0, 0xFF, 0xFB};
      for (size_t j = 0x160; j + 3 < r.size(); j += 5 + rnd() % 4) {
        uint32_t k = rnd() % 8;
        if (k == 0) { r[j] = 0xEA; r[j + 1] = rnd(); r[j + 2] = 0x20 + rnd() % 48; }          // ld ($2000-$4FFF),a
        else if (k < 5) { r[j] = 0xF0; r[j + 1] = reads[rnd() % 5]; r[j + 2] = 0xA8 + rnd() % 8; }   // read it and mix it in
        else { r[j] = 0xE0; r[j + 1] = writes[rnd() % sizeof writes]; }
      }
      memcpy(&r[0x150], first, sizeof first);
      for (int v = 0x40; v <= 0x60; v += 8) { r[v] = 0x04; r[v + 1] = 0xD9; }                // interrupts: inc b, reti
    }
    int at = compare(r.data(), 60, "random", true); alike += at < 0; for (int j = 1; j < 23040; j++) if (b.fb[j] != b.fb[0]) { screens++; break; }
  }
  printf("  random programs: %d of 400 the same as the untouched emulator for 60 frames (%ld with something on screen, %d stopped early by our two-frame limit)\n", alike, screens, cutShort); CHECK(cutShort < 20, "%d", cutShort);
  CHECK(alike == 400, "%d", alike);
}

// Junk after a good header must not crash, hang or touch memory it should not.
void junk() {
  const uint8_t kinds[][2] = {{0, 0}, {1, 0}, {3, 1}, {3, 2}, {3, 3}, {6, 0}, {9, 2}, {0x10, 3}, {0x10, 2}, {0x13, 3}, {0x1B, 3}, {0x1E, 2}, {0x1E, 0}};
  int runs = 0, ended = 0;
  for (int i = 0; i < 1300; i++) {
    seed = i + 99; Bytes r = load("save.gb");
    if (i % 4 == 3) r.resize(131072);
    for (size_t j = 0x150; j < r.size(); j++) { uint8_t v = rnd(); if (i % 2 && strchr("\xD3\xDB\xDD\xE3\xE4\xEB\xEC\xED\xF4\xFC\xFD", v)) v = 0; r[j] = v; }
    for (int j = 0; j < 0x100; j++) r[j] = i % 2 ? 0xC9 : rnd();
    r[0x147] = kinds[i % 13][0]; r[0x149] = kinds[i % 13][1]; r[0x148] = i % 4 == 3 ? 2 : 0;
    uint8_t s = 0; for (int j = 0x134; j < 0x14D; j++) s = s - r[j] - 1; r[0x14D] = s;
    saved.clear(); CHECK(launch(r), "%s", err);
    for (int j = 0; j < 60; j++) tick(rnd() & 0xF3, rnd() & 0xF3);
    runs++; ended += mode() == "over"; gbApi.stop();
  }
  CHECK(live == 0); CHECK(ended > 100 && ended < runs, "%d", ended);
  printf("  junk: %d runs, %d ended with the message\n", runs, ended);
}

int main(int argc, char **argv) {
  dir = argv[1]; if (argc > 2) pics = argv[2];
  if (argc > 3) {                                    // speed only
    Bytes r = load("heavy.gb"); refStart(r.data()); oursStart(r.data());
    for (int draw = 1; draw >= 0; draw--) { ours.fb = draw ? b.fb : nullptr; clock_t t = clock(); for (int i = 0; i < 6000; i++) gb_run_frame(&ours); printf("ours, %s: %.0f frames a second\n", draw ? "drawing" : "not drawing", 6000.0 * CLOCKS_PER_SEC / (clock() - t)); }
    printf("untouched, drawing: %.0f frames a second\n", 6000 / refTime(6000));
    return 0;
  }
  struct { const char *name; void (*run)(); } all[] = {{"headers", headers}, {"scroll", scroll}, {"pausing", pausing}, {"busy", busy}, {"speed", speed}, {"bank switching", bankSwitching}, {"saves", saves}, {"never quiet", neverQuiet}, {"failed save", failedSave}, {"faults", faults}, {"same as untouched", same}, {"junk", junk}};
  for (auto &t : all) { int f0 = fails, c0 = checks; puts(t.name); t.run(); printf("  %d checks, %d failed\n", checks - c0, fails - f0); }
  gbApi.stop(); free(romNow);
  printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "PASSED", checks, fails);
  return fails != 0;
}
