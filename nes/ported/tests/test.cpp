// Host tests for the NES core and nesApi. Built and run by run.sh: test <roms> [<pictures>] [speed | play <game file> <script>]
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <string>
#include <vector>
int allowed = -1; size_t inUse = 0, most = 0;       // how many more allocations may work; bytes held now and at most
void *countedCalloc(size_t a, size_t b) {
  if (!allowed) return nullptr;
  if (allowed > 0) allowed--;
  inUse += a * b; most = std::max(most, inUse);
  size_t *p = (size_t *)calloc(1, a * b + 16);
  *p = a * b;
  return p + 2;
}
void countedFree(void *p) { if (!p) return; inUse -= ((size_t *)p)[-2]; free((size_t *)p - 2); }
#define calloc countedCalloc
#define free countedFree
#include "../cpu.cpp"
#include "../ppu.cpp"
#include "../mapper.cpp"
#include "../nes.cpp"
#undef calloc
#undef free
#include "ref/ref.h"

typedef std::vector<uint8_t> Bytes;
int fails = 0, checks = 0;
#define CHECK(x, ...) do { checks++; if (!(x)) { if (++fails < 40) { printf("FAIL line %d: %s  ", __LINE__, #x); printf("" __VA_ARGS__); puts(""); } } } while (0)

// ---------- The board, faked ----------
uint8_t *romNow = nullptr; uint32_t romLen = 0;      // exactly as long as the file, so the sanitizer sees any read past it
Bytes saved(NES_WRAM);
int writes = 0;
uint32_t now = 0;
extern "C" {
int host_kv_get(const char *, int d) { return d; }
void host_kv_set(const char *, int) {}
const uint8_t *host_rom(uint32_t *len) { *len = romLen; return romNow; }
int host_save_read(uint8_t *to, uint32_t n) { memcpy(to, saved.data(), n); return n; }
void host_save_write(const uint8_t *from, uint32_t n, uint32_t at) {
  if (at + n > saved.size()) { puts("FAIL: write past the save place"); exit(1); }
  memcpy(&saved[at], from, n); writes++;
}
}
std::string dir, pics;
Bytes loadFile(const std::string &path) {
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) { printf("no %s\n", path.c_str()); exit(1); }
  Bytes b(2 << 20); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f);
  return b;
}
Bytes load(const char *name) { return loadFile(dir + "/" + name + ".nes"); }
void insert(const Bytes &b) { free(romNow); romNow = b.empty() ? nullptr : (uint8_t *)malloc(b.size()); if (romNow) memcpy(romNow, b.data(), b.size()); romLen = b.size(); }
char err[80];
Frame f;
bool launch(const Bytes &b) { nesApi.stop(); insert(b); err[0] = 0; now = 0; writes = 0; return nesApi.start(1, err, sizeof err); }
bool tick(uint16_t held = 0, uint16_t pressed = 0, uint32_t ms = 17) { now += ms; return nesApi.frame({held, pressed, false, 0}, now, &f); }
void play(uint32_t ms, uint16_t held = 0) { for (uint32_t end = now + ms; now < end;) tick(held); }
std::string mode() { GameState s; nesApi.state(&s); return s.state; }
uint32_t seed = 1;
uint32_t rnd() { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }

void savePpm(const std::string &name, int w, int h, const uint8_t *px, const uint16_t *pal) {
  if (pics.empty()) return;
  FILE *o = fopen((pics + "/" + name + ".ppm").c_str(), "wb");
  fprintf(o, "P6 %d %d 255\n", w, h);
  for (int i = 0; i < w * h; i++) { uint16_t c = pal[px[i]]; fputc((c >> 11) * 255 / 31, o); fputc((c >> 5 & 63) * 255 / 63, o); fputc((c & 31) * 255 / 31, o); }
  fclose(o);
}
void picture(const char *name) { savePpm(name, f.w, f.h, f.px, f.pal); }

// ---------- CPU ----------
struct Bench {                                       // a machine whose ROM the test can write
  Bytes rom = Bytes(16 + 0x8000 + 0x2000);
  Nes *n; void *ref;
  Bench() { memcpy(rom.data(), "NES\x1A\x02\x01", 6); n = nesOpen(rom.data()); ref = refOpen(rom.data(), rom.size()); }
  ~Bench() { nesClose(n); refClose(ref); }
  uint8_t &at(int a) { return a < 0x2000 ? n->ram[a & 0x7FF] : rom[16 + a - 0x8000]; }
  void put(int a, std::initializer_list<int> b) { for (int v : b) at(a++) = v; }
  int step() { n->left = n->hold = 0; cpuRun(*n, 1); return 1 - n->left; }   // one instruction; its cycles
};

struct Op { uint8_t code; const char *mode; };
const Op OFFICIAL[] = {
#define ALU(c) {c + 1, "ix"}, {c + 5, "z"}, {c + 9, "#"}, {c + 13, "a"}, {c + 17, "iy"}, {c + 21, "zx"}, {c + 25, "ay"}, {c + 29, "ax"}
  ALU(0x00), ALU(0x20), ALU(0x40), ALU(0x60), ALU(0xA0), ALU(0xC0), ALU(0xE0),
  {0x81, "ix"}, {0x85, "z"}, {0x8D, "a"}, {0x91, "iy"}, {0x95, "zx"}, {0x99, "ay"}, {0x9D, "ax"},
#define RMW(c) {c + 6, "z"}, {c + 14, "a"}, {c + 22, "zx"}, {c + 30, "ax"}
  RMW(0x00), RMW(0x20), RMW(0x40), RMW(0x60), RMW(0xC0), RMW(0xE0), {0x0A, ""}, {0x2A, ""}, {0x4A, ""}, {0x6A, ""},
  {0x86, "z"}, {0x8E, "a"}, {0x96, "zy"}, {0x84, "z"}, {0x8C, "a"}, {0x94, "zx"}, {0xA2, "#"}, {0xA6, "z"}, {0xAE, "a"}, {0xB6, "zy"}, {0xBE, "ay"},
  {0xA0, "#"}, {0xA4, "z"}, {0xAC, "a"}, {0xB4, "zx"}, {0xBC, "ax"}, {0xC0, "#"}, {0xC4, "z"}, {0xCC, "a"}, {0xE0, "#"}, {0xE4, "z"}, {0xEC, "a"},
  {0x24, "z"}, {0x2C, "a"}, {0x4C, "a"}, {0x6C, "a"}, {0x20, "a"}, {0x60, ""}, {0x40, ""},
  {0x10, "r"}, {0x30, "r"}, {0x50, "r"}, {0x70, "r"}, {0x90, "r"}, {0xB0, "r"}, {0xD0, "r"}, {0xF0, "r"},
  {0x08, ""}, {0x18, ""}, {0x28, ""}, {0x38, ""}, {0x48, ""}, {0x58, ""}, {0x68, ""}, {0x78, ""}, {0x88, ""}, {0x8A, ""}, {0x98, ""}, {0x9A, ""},
  {0xA8, ""}, {0xAA, ""}, {0xB8, ""}, {0xBA, ""}, {0xC8, ""}, {0xCA, ""}, {0xD8, ""}, {0xE8, ""}, {0xEA, ""}, {0xF8, ""}};
// The unofficial ones that do two official things to the same byte
const struct { uint8_t base, first, second; } PAIRS[] = {   // absolute forms of what they stand for
  {0x03, 0x0E, 0x0D}, {0x23, 0x2E, 0x2D}, {0x43, 0x4E, 0x4D}, {0x63, 0x6E, 0x6D}, {0xC3, 0xCE, 0xCD}, {0xE3, 0xEE, 0xED}, {0xA3, 0xAD, 0xAE}};

uint8_t high() { uint8_t v = rnd(); return v < 0x80 ? v & 0x07 : v; }   // the upper half of an address in RAM or ROM
int target(Bench &b, const std::string &m, int pc) {                     // where the instruction works
  int lo = b.at(pc + 1), ab = lo | b.at(pc + 2) << 8; Nes &n = *b.n;
  auto zp = [&](int a) { return n.ram[a & 255] | n.ram[(a + 1) & 255] << 8; };
  return (m == "z" ? lo : m == "zx" ? (lo + n.x) & 255 : m == "zy" ? (lo + n.y) & 255 : m == "a" ? ab : m == "ax" ? ab + n.x : m == "ay" ? ab + n.y
        : m == "ix" ? zp(lo + n.x) : m == "iy" ? zp(lo) + n.y : pc) & 0xFFFF;
}
int setUp(Bench &b, uint8_t code, const std::string &m) {
  Nes &n = *b.n;
  bool ind = m[0] == 'i';
  for (int i = 0; i < 0x800; i++) n.ram[i] = ind ? high() : rnd();
  int pc = 0x8000 + rnd() % 0x7F00;
  if (rnd() % 4 == 0) pc = (pc & 0xF800) + 0x7FD + rnd() % 3;            // across the end of a fetch page
  if (pc > 0xFFF0) pc = 0xF000;
  b.put(pc, {code, (int)(rnd() & 255), m[0] == 'a' ? high() : (int)(rnd() & 255)});
  n.pc = pc; n.a = rnd(); n.x = rnd(); n.y = rnd(); n.s = rnd(); n.p = rnd() | 0x20; n.irq = 0;
  return pc;
}
bool away(int a) { return a >= 0x2000 && a < 0x8000; }

void cpuAgainstReference() {
  Bench b;
  Nes &n = *b.n;
  for (int i = 0; i < 0x8000; i++) b.rom[16 + i] = rnd();
  for (const Op &op : OFFICIAL) for (int k = 0; k < 400; k++) {
    int pc = setUp(b, op.code, op.mode);
    if (away(target(b, op.mode, pc))) continue;
    if (op.code == 0x28 || op.code == 0x40) n.irq = 0;
    memcpy(refRam(b.ref), n.ram, 0x800);
    RefCpu r = {n.pc, n.a, n.x, n.y, n.s, n.p};
    int want = refStep(b.ref, &r), got = b.step();
    bool same = r.pc == n.pc && r.a == n.a && r.x == n.x && r.y == n.y && r.s == n.s && !((r.p ^ n.p) & 0xCF);
    CHECK(same, "%02X: pc %04X/%04X a %02X/%02X x %02X/%02X y %02X/%02X s %02X/%02X p %02X/%02X", op.code, n.pc, r.pc, n.a, r.a, n.x, r.x, n.y, r.y, n.s, r.s, n.p, r.p);
    CHECK(want == got, "%02X at %04X: %d cycles, not %d", op.code, pc, got, want);
    CHECK(!memcmp(refRam(b.ref), n.ram, 0x800), "%02X changes memory another way", op.code);
  }
  const struct { int add; const char *mode; int cycles, load; } FORMS[] = {
    {0, "ix", 8, 6}, {4, "z", 5, 3}, {12, "a", 6, 4}, {16, "iy", 8, 5}, {20, "zx", 6, 4}, {24, "ay", 7, 4}, {28, "ax", 7, 4}};
  for (auto &p : PAIRS) for (auto form : FORMS) for (int k = 0; k < 200; k++) {
    bool lax = p.base == 0xA3;
    if (p.base + form.add == 0xBB) continue;         // that place holds something else
    std::string m = form.mode;
    if (lax && m == "zx") m = "zy";
    if (lax && m == "ax") continue;
    int pc = setUp(b, p.base + form.add, m), to = target(b, m, pc);
    if (to >= 0x2000) continue;                      // in ROM the second half would see the unchanged byte
    bool cross = lax && (m == "iy" || m == "ay") && (to & 255) < n.y;
    memcpy(refRam(b.ref), n.ram, 0x800);
    RefCpu r = {0x9000, n.a, n.x, n.y, n.s, n.p};
    uint8_t keep[3], code[3] = {p.first, (uint8_t)to, (uint8_t)(to >> 8)};
    memcpy(keep, &b.at(0x9000), 3);
    memcpy(&b.at(0x9000), code, 3); refStep(b.ref, &r); r.pc = 0x9000;
    b.at(0x9000) = p.second; refStep(b.ref, &r);
    memcpy(&b.at(0x9000), keep, 3);
    int got = b.step(), want = lax ? form.load + cross : form.cycles;
    CHECK(r.a == n.a && r.x == n.x && r.y == n.y && !((r.p ^ n.p) & 0xCF), "%02X: a %02X/%02X x %02X/%02X p %02X/%02X", p.base + form.add, n.a, r.a, n.x, r.x, n.p, r.p);
    CHECK(got == want, "%02X: %d cycles, not %d", p.base + form.add, got, want);
    CHECK(!memcmp(refRam(b.ref), n.ram, 0x800), "%02X changes memory another way", p.base + form.add);
  }
}

// Worked out by hand from the 6502 books
void cpuByHand() {
  Bench b;
  Nes &n = *b.n;
  auto run = [&](std::initializer_list<int> code, int a, int x, int y, int p) {
    b.put(0x8000, code); n.pc = 0x8000; n.a = a; n.x = x; n.y = y; n.p = p | 0x20; n.s = 0xFD;
    return b.step();
  };
#define IS(cyc, A_, P_) CHECK(c == cyc && n.a == A_ && n.p == (P_ | 0x20), "cycles %d a %02X p %02X", c, n.a, n.p)
  int c;
  c = run({0x69, 0x50}, 0x50, 0, 0, 0); IS(2, 0xA0, 0xC0);          // ADC: two positives give a negative: N and V
  c = run({0x69, 0x90}, 0xD0, 0, 0, 1); IS(2, 0x61, 0x41);          // V and C, and the carry goes in
  c = run({0x69, 0x01}, 0xFF, 0, 0, 0); IS(2, 0x00, 0x03);
  c = run({0x69, 0x09}, 0x09, 0, 0, 8); IS(2, 0x12, 0x08);          // decimal mode does nothing on this chip
  c = run({0xE9, 0xB0}, 0x50, 0, 0, 1); IS(2, 0xA0, 0xC0);
  c = run({0xE9, 0x01}, 0x00, 0, 0, 0); IS(2, 0xFE, 0x80);
  c = run({0xEB, 0x01}, 0x05, 0, 0, 1); IS(2, 0x04, 0x01);          // the other SBC
  c = run({0xC9, 0x40}, 0x40, 0, 0, 0); IS(2, 0x40, 0x03);
  n.ram[0x10] = 0xC0; c = run({0x24, 0x10}, 0x01, 0, 0, 0); IS(3, 0x01, 0xC2);
  c = run({0x0B, 0xF0}, 0x9F, 0, 0, 0); IS(2, 0x90, 0x81);          // ANC
  c = run({0x4B, 0xFF}, 0x03, 0, 0, 0); IS(2, 0x01, 0x01);          // ALR
  c = run({0x6B, 0xFF}, 0x80, 0, 0, 1); IS(2, 0xC0, 0xC1);          // ARR: C is bit 6, V is bit 6 xor bit 5
  c = run({0xCB, 0x02}, 0x0F, 0x07, 0, 0); IS(2, 0x0F, 0x01); CHECK(n.x == 5);   // AXS
  c = run({0x87, 0x20}, 0xF0, 0x3C, 0, 0); IS(3, 0xF0, 0x00); CHECK(n.ram[0x20] == 0x30);   // SAX
  c = run({0x1C, 0xFF, 0x02}, 1, 1, 0, 0); IS(5, 1, 0); CHECK(n.pc == 0x8003);   // NOP $02FF,X over a page
  c = run({0x1C, 0xF0, 0x02}, 1, 1, 0, 0); IS(4, 1, 0);
  for (int op : {0x1A, 0x3A, 0x5A, 0x7A, 0xDA, 0xFA}) { c = run({op}, 1, 1, 0, 0); IS(2, 1, 0); CHECK(n.pc == 0x8001); }
  for (int op : {0x80, 0x82, 0x89, 0xC2, 0xE2}) { c = run({op, 0}, 1, 1, 0, 0); IS(2, 1, 0); CHECK(n.pc == 0x8002); }
  n.ram[0xFF] = 0x34; n.ram[0] = 0x02; n.ram[0x234] = 0x99;
  c = run({0xB1, 0xFF}, 0, 0, 0, 0); IS(5, 0x99, 0x80);              // the pointer wraps inside page zero
  b.at(0x90FF) = 0x34; b.at(0x9100) = 0xEE; b.at(0x9000) = 0x92;
  c = run({0x6C, 0xFF, 0x90}, 0, 0, 0, 0); CHECK(n.pc == 0x9234 && c == 5, "%04X", n.pc);   // JMP () keeps its page
  b.put(0x80FD, {0xF0, 0x01}); n.pc = 0x80FD; n.p = 0x22; c = b.step(); CHECK(c == 4 && n.pc == 0x8100);
  b.put(0x80F0, {0xF0, 0x01}); n.pc = 0x80F0; n.p = 0x22; c = b.step(); CHECK(c == 3 && n.pc == 0x80F3);
  b.put(0xFFFA, {0x00, 0xA0, 0x00, 0x80, 0x00, 0xB0});
  c = run({0x00, 0x00}, 0, 0, 0, 1);                                 // BRK
  CHECK(c == 7 && n.pc == 0xB000 && n.ram[0x1FD] == 0x80 && n.ram[0x1FC] == 0x02 && n.ram[0x1FB] == 0x31 && n.p & 4, "%02X", n.ram[0x1FB]);
  b.put(0xA000, {0xEA}); n.pc = 0x8000; n.p = 0x25; n.s = 0xFD; n.nmi = true; n.left = 0; cpuRun(n, 8);   // NMI, with I set
  CHECK(n.pc == 0xA001 && n.ram[0x1FB] == 0x25 && n.left <= 0, "%04X", n.pc);
  b.put(0x8000, {0x58, 0xEA, 0xEA}); b.put(0xB000, {0xEA});
  n.pc = 0x8000; n.p = 0x24; n.s = 0xFD; n.irq = IRQ_MAPPER; n.left = 0; cpuRun(n, 11);   // CLI lets a waiting IRQ in
  CHECK(n.pc >= 0xB000 && !(n.ram[0x1FB] & 4), "%04X", n.pc);
  n.irq = 0; n.p = 0x20; n.pc = 0x8000; n.irq = 0; b.put(0x8000, {0x02}); n.left = 0; cpuRun(n, 100); CHECK(n.jammed);
}

// A wait loop is skipped in one go: the same end, to the cycle, as running each turn
void waitLoops() {
  for (int kind = 0; kind < 3; kind++) for (int cycles = 1; cycles < 400; cycles += 1 + cycles / 60) for (int at : {0x8100, 0x80FD, 0x80FC, 0x80FB, 0x87FC}) {
    uint16_t pc[2]; int left[2]; uint8_t p[2];
    for (int slow = 0; slow < 2; slow++) {
      Bench b; Nes &n = *b.n;
      if (kind == 0) b.put(at, {0xA5, 0x20, 0xF0, 0xFC});
      if (kind == 1) { b.put(at, {0xAD, 0x20, 0x03, 0xD0, 0xFB}); n.ram[0x320] = 0x81; }
      if (kind == 2) b.put(at, {0x4C, at & 255, at >> 8});
      n.pc = at;
      int want = cycles;
      if (slow) { n.left = 0; while (want > 0) want -= b.step(); }
      else { cpuRun(n, cycles); want = n.left; }
      pc[slow] = n.pc; left[slow] = want; p[slow] = n.p;
    }
    CHECK(pc[0] == pc[1] && left[0] == left[1] && p[0] == p[1], "kind %d cycles %d at %04X: %04X %d, not %04X %d", kind, cycles, at, pc[0], left[0], pc[1], left[1]);
  }
}

// ---------- Pictures against the reference ----------
Bytes squeeze(const uint8_t *s) {                    // the reference's 256 x 240 as we would show it, written another way
  const int EMPTY = 0x0F;                            // the backdrop of all our games
  auto across = [&](int y) {
    std::vector<int> o;
    for (int x = 0; x < 255; x++) {
      int c = s[y * 256 + x];
      if (x % 8 == 7) { if (c == EMPTY || c == s[y * 256 + x - 1]) c = s[y * 256 + x + 1]; o.push_back(c); }
      else if (x % 8 || !x) o.push_back(c);
    }
    return o;
  };
  Bytes out;
  for (int y = 6; out.size() < (size_t)NES_W * NES_H; y++) {
    if (y % 4 == 0) continue;
    auto r = across(y);
    if (y % 4 == 3) {
      auto above = across(y - 1), below = across(y + 1);
      for (size_t i = 0; i < r.size(); i++) if (r[i] == above[i] || (y % 8 == 7 && r[i] == EMPTY)) r[i] = below[i];
    }
    for (int c : r) out.push_back(c);
  }
  return out;
}
// Both play the game; each of our late frames must be one of the reference's, always the same number of frames apart.
void againstReference(const char *name, int frames, int mayDiffer = 0) {
  Bytes rom = load(name);
  Nes *n = nesOpen(rom.data());
  void *r = refOpen(rom.data(), rom.size());
  std::vector<Bytes> ref, ours;
  for (int i = 0; i < frames; i++) {
    Bytes px(NES_W * NES_H);
    nesFrame(*n, 0, px.data()); refFrame(r, 0);
    ours.push_back(px); ref.push_back(squeeze(refScreen(r)));
  }
  int best = 1 << 30, shift = 0;
  for (int d = -3; d <= 3; d++) {
    int worst = 0;
    for (int i = 10; i < frames - 3; i++) {
      int bad = 0;
      for (int k = 0; k < NES_W * NES_H; k++) bad += ours[i][k] != ref[i + d][k];
      worst = std::max(worst, bad);
    }
    if (worst < best) { best = worst; shift = d; }
  }
  printf("  %s: at most %d of %d pixels differ, %d frames apart\n", name, best, NES_W * NES_H, shift);
  CHECK(best <= mayDiffer, "%s", name);
  uint16_t pal[256] = {};
  for (int i = 0; i < 64; i++) pal[i] = COLORS[i];
  savePpm(name, NES_W, NES_H, ours[frames - 4].data(), pal);
  savePpm(std::string(name) + "_ref", NES_W, NES_H, ref[frames - 4 + shift].data(), pal);
  int colors = 0; bool seen[64] = {}; for (uint8_t c : ours[frames - 4]) if (!seen[c]) { seen[c] = true; colors++; }
  CHECK(colors > 2, "%s is empty", name);
  nesClose(n); refClose(r);
}

// Frames that are not drawn must leave the machine as if they had been
void undrawn() {
  for (const char *name : {"light", "heavy", "split", "sprites", "mmc3"}) {
    Bytes rom = load(name), px(NES_W * NES_H);
    Nes *a = nesOpen(rom.data()), *b = nesOpen(rom.data());
    for (int i = 0; i < 90; i++) {
      nesFrame(*a, i & 0x80, px.data()); nesFrame(*b, i & 0x80, nullptr);
      CHECK(!memcmp(a->ram, b->ram, 0x800) && !memcmp(a->oam, b->oam, 256) && !memcmp(a->vram, b->vram, 0x800), "%s frame %d", name, i);
      CHECK(a->pc == b->pc && a->left == b->left && a->status == b->status && a->v == b->v, "%s frame %d: %02X %02X", name, i, a->status, b->status);
    }
    nesClose(a); nesClose(b);
  }
}

// ---------- Mappers ----------
void mappers() {
  auto open = [](const char *name) { static Bytes rom; rom = load(name); return nesOpen(rom.data()); };
  auto bank = [](Nes *n, int slot) { return (int)peek(*n, 0x8000 + slot * 0x2000 + 0x1FF0); };   // 8 KB slots
#define PRG(a, b, c, d) CHECK(bank(n, 0) == a && bank(n, 1) == b && bank(n, 2) == c && bank(n, 3) == d, "%d %d %d %d", bank(n, 0), bank(n, 1), bank(n, 2), bank(n, 3))
#define CHR(...) do { const int want[8] = {__VA_ARGS__}; for (int i = 0; i < 8; i++) CHECK(n->chr[i][5] == want[i], "page %d: %d", i, n->chr[i][5]); } while (0)
  Nes *n = open("banks2");
  PRG(0, 1, 14, 15); nesWrite(*n, 0x8000, 5); PRG(10, 11, 14, 15); nesWrite(*n, 0xFFFF, 9); PRG(2, 3, 14, 15);
  ppuWrite(*n, 6, 0x12); ppuWrite(*n, 6, 0x34); ppuWrite(*n, 7, 0xAB); CHECK(n->chrRam[0x1234] == 0xAB);
  nesClose(n);
  n = open("banks3");
  PRG(0, 1, 2, 3); CHR(0, 1, 2, 3, 4, 5, 6, 7); nesWrite(*n, 0x8000, 2); CHR(16, 17, 18, 19, 20, 21, 22, 23); nesWrite(*n, 0x8000, 7); CHR(24, 25, 26, 27, 28, 29, 30, 31);
  ppuWrite(*n, 6, 0); ppuWrite(*n, 6, 0); ppuWrite(*n, 7, 0xAB); CHR(24, 25, 26, 27, 28, 29, 30, 31);   // ROM keeps
  nesClose(n);
  n = open("banks1");
  auto serial = [&](int a, int v) { for (int i = 0; i < 5; i++) nesWrite(*n, a, v >> i & 1); };
  PRG(0, 1, 30, 31);
  serial(0xE000, 3); PRG(6, 7, 30, 31);
  serial(0x8000, 0x0B); PRG(0, 1, 6, 7); CHECK(n->mirror == MIRROR_H);
  serial(0x8000, 0x02); PRG(4, 5, 6, 7); CHECK(n->mirror == MIRROR_V);
  serial(0xA000, 3); CHR(8, 9, 10, 11, 12, 13, 14, 15);                  // 8 KB: the low bit is ignored
  serial(0x8000, 0x10); serial(0xC000, 6); CHR(12, 13, 14, 15, 24, 25, 26, 27); CHECK(n->mirror == MIRROR_LOW);
  nesWrite(*n, 0xE000, 1); nesWrite(*n, 0xE000, 1); nesWrite(*n, 0xE000, 0x80); PRG(6, 7, 30, 31);   // reset drops half a value
  serial(0xE000, 1); PRG(2, 3, 30, 31);
  nesClose(n);
  n = open("banks1big");
  PRG(0, 1, 30, 31); serial(0xA000, 0x10); PRG(32, 33, 62, 63); serial(0xE000, 2); PRG(36, 37, 62, 63);
  nesClose(n);
  n = open("banks4");
  auto r = [&](int which, int v) { nesWrite(*n, 0x8000, which); nesWrite(*n, 0x8001, v); };
  r(6, 3); r(7, 4); PRG(3, 4, 14, 15);
  r(0, 10); r(1, 21); r(2, 30); r(3, 31); r(4, 32); r(5, 33); CHR(10, 11, 20, 21, 30, 31, 32, 33);
  nesWrite(*n, 0x8000, 0xC0); CHR(30, 31, 32, 33, 10, 11, 20, 21); PRG(14, 4, 3, 15);
  nesWrite(*n, 0xA000, 1); CHECK(n->mirror == MIRROR_H); nesWrite(*n, 0xA000, 0); CHECK(n->mirror == MIRROR_V);
  nesWrite(*n, 0xC000, 3); nesWrite(*n, 0xC001, 0); nesWrite(*n, 0xE001, 0);
  for (int i = 0; i < 3; i++) { mapLine(*n); CHECK(!n->irq, "early %d", i); }
  mapLine(*n); CHECK(n->irq == IRQ_MAPPER); nesWrite(*n, 0xE000, 0); CHECK(!n->irq);
  nesWrite(*n, 0x6000, 0x5A); nesWrite(*n, 0x7FFF, 0xA5); CHECK(peek(*n, 0x6000) == 0x5A && peek(*n, 0x7FFF) == 0xA5 && n->wramDirty == 3);
  nesClose(n);
  // Both mirrorings, as the two bits of the name table address
  for (int vertical = 0; vertical < 2; vertical++) {
    Bytes rom = load("light"); rom[6] = vertical;
    n = nesOpen(rom.data());
    CHECK((n->nt[0] == n->nt[1]) == !vertical && (n->nt[0] == n->nt[2]) == vertical && n->nt[0] != n->nt[3]);
    nesClose(n);
  }
}

// ---------- Registers games look at ----------
void registers() {
  Bytes rom = load("light");
  Nes *n = nesOpen(rom.data());
  nesWrite(*n, 0x4015, 1); nesWrite(*n, 0x4000, 0); nesWrite(*n, 0x4003, 0x18); CHECK(nesRead(*n, 0x4015) == 1);   // length 2
  apuRun(*n, 14913); CHECK(nesRead(*n, 0x4015) == 1); apuRun(*n, 14916); 
  CHECK(nesRead(*n, 0x4015) == 0x40, "the note ends, the frame interrupt shows"); CHECK(nesRead(*n, 0x4015) == 0, "reading clears it"); CHECK(!n->irq);
  nesWrite(*n, 0x4000, 0x20); nesWrite(*n, 0x4003, 0x18); apuRun(*n, 29830); apuRun(*n, 29830); CHECK(nesRead(*n, 0x4015) == 0x41, "a held note stays");
  nesWrite(*n, 0x4015, 0); CHECK(!(nesRead(*n, 0x4015) & 1));
  apuRun(*n, 29830); CHECK(n->irq == IRQ_FRAME); nesWrite(*n, 0x4017, 0x40); CHECK(!n->irq); apuRun(*n, 60000); CHECK(!n->irq);
  nesWrite(*n, 0x4017, 0x80); apuRun(*n, 60000); CHECK(!n->irq);
  nesWrite(*n, 0x4010, 0x8F); nesWrite(*n, 0x4013, 0); nesWrite(*n, 0x4015, 0x10); CHECK(nesRead(*n, 0x4015) == 0x10);   // 1 byte, 432 cycles
  apuRun(*n, 431); CHECK(!n->irq); apuRun(*n, 2); CHECK(nesRead(*n, 0x4015) == 0x80); nesWrite(*n, 0x4015, 0); CHECK(!n->irq);
  for (int i = 0; i < 10; i++) nesFrame(*n, 0, nullptr);
  n->oamAddr = 0; ppuWrite(*n, 0, 0);
  ppuWrite(*n, 6, 0x20); ppuWrite(*n, 6, 0x00); ppuWrite(*n, 7, 0x11); ppuWrite(*n, 7, 0x22);
  ppuWrite(*n, 6, 0x20); ppuWrite(*n, 6, 0x00); ppuRead(*n, 7); CHECK(ppuRead(*n, 7) == 0x11 && ppuRead(*n, 7) == 0x22, "reads come one late");
  ppuWrite(*n, 6, 0x3F); ppuWrite(*n, 6, 0x10); ppuWrite(*n, 7, 0x2A); ppuWrite(*n, 6, 0x3F); ppuWrite(*n, 6, 0x00); CHECK(ppuRead(*n, 7) == 0x2A, "colours do not, and 3F10 is 3F00");
  n->status = 0x80; ppuWrite(*n, 5, 1); CHECK(ppuRead(*n, 2) & 0x80); CHECK(!(ppuRead(*n, 2) & 0x80)); CHECK(!n->second);
  nesClose(n);
}

// ---------- Headers ----------
void headers() {
  Bytes good = load("light");
  char title[17], e[80];
  auto why = [&](Bytes b, uint32_t len) -> std::string { e[0] = 0; return nesHeaderOk(b.data(), len, title, e, sizeof e) ? "ok" : e; };
  auto with = [&](int at, int v) { Bytes b = good; b[at] = v; return why(b, b.size()); };
  const std::string NOT = "This is not an NES game.", BIG = "This game is too big. The limit is 1 MB.", ODD = "This game needs a special cartridge that will not work here.", CUT = "Part of this file is missing.";
  CHECK(with(0, 'N') == "ok"); CHECK(!strcmp(title, "NES game"));
  CHECK(why(good, 0) == NOT); CHECK(why(good, 15) == NOT); CHECK(with(0, 'X') == NOT); CHECK(with(3, 0) == NOT); CHECK(with(4, 0) == NOT);
  CHECK(why(good, 1048577) == BIG); CHECK(why(good, good.size() - 1) == CUT); CHECK(with(4, 2) == CUT); CHECK(with(5, 255) == CUT);
  for (int m = 0; m < 256; m++) { Bytes b = good; b[6] = m << 4; b[7] = m & 0xF0; CHECK(why(b, b.size()) == (m <= 4 ? "ok" : ODD), "mapper %d", m); }
  CHECK(with(6, 4) == "This game file has been changed in a way that will not work here."); CHECK(with(7, 1) == ODD);
  Bytes b = good; memcpy(&b[7], "DiskDude!", 9); CHECK(why(b, b.size()) == "ok", "an old tool's name in the header");
  b = good; b[7] = 8; CHECK(why(b, b.size()) == "ok"); b[8] = 1; CHECK(why(b, b.size()) == ODD); b[8] = 0; b[9] = 1; CHECK(why(b, b.size()) == BIG);
  CHECK(!nesHeaderOk(good.data(), 3, title, nullptr, 0));
}

// ---------- The game wrapper ----------
int blackBox() { int c = 0; for (int i = 0; i < f.w * f.h; i++) c += f.px[i] == BOX; return c; }
void input() {
  CHECK(launch(load("pad")), "%s", err);
  CHECK(tick(0, 0, 1)); play(300);
  auto ram = [&](int a) { return g->nes->ram[a]; };
  const struct { int pad, nes; } KEYS[] = {{PAD_A, 1}, {PAD_B, 2}, {PAD_SELECT, 4}, {PAD_START, 8}, {PAD_UP, 16}, {PAD_DOWN, 32}, {PAD_LEFT, 64}, {PAD_RIGHT, 128},
    {PAD_LEFT | PAD_RIGHT, 0}, {PAD_UP | PAD_DOWN, 0}, {PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_A, 17}, {0xFF, 0}, {PAD_A | PAD_B | PAD_RIGHT | PAD_DOWN, 163}};
  for (auto k : KEYS) {
    if (k.pad == 0xFF) continue;                     // START with SELECT pauses; below
    tick(k.pad, k.pad); play(100, k.pad); CHECK(ram(0x10) == k.nes, "%X gives %X", k.pad, ram(0x10)); CHECK(ram(0x11) == 0x41, "the ninth read"); play(100); CHECK(ram(0x10) == 0);
  }
  int bad = 0;
  for (int i = 0; i < 4000; i++) { uint16_t p = rnd() & 0xF3; tick(p, rnd() & p); int v = ram(0x10); bad += (v & 0x30) == 0x30 || (v & 0xC0) == 0xC0; }
  CHECK(!bad);
  play(200); g->nes->ram[0x12] = 0; tick(0, PAD_A, 5); play(100); CHECK(ram(0x12) == 1, "a tap between two frames is seen");
  // Pause and back
  play(100, PAD_SELECT); int before = 0;
  CHECK(tick(PAD_SELECT | PAD_START, PAD_START)); CHECK(mode() == "pause"); CHECK(blackBox() > 4000); picture("paused");
  before = ram(0x20); play(2000); CHECK(ram(0x20) == before && mode() == "pause", "it stands still"); tick(PAD_B, PAD_B); CHECK(mode() == "pause");
  g->nes->ram[0x12] = 0;
  tick(PAD_START, PAD_START); CHECK(mode() == "play"); CHECK(blackBox() == 0); play(300, PAD_START); CHECK(ram(0x20) != before && ram(0x12) == 0, "the press that resumes stays out: %X", ram(0x12));
  play(100); tick(PAD_START, PAD_START); play(100); CHECK(ram(0x12) == 8, "the next one gets in");
  nesApi.pause(); CHECK(mode() == "pause"); nesApi.pause(); CHECK(mode() == "pause"); tick(PAD_A, PAD_A); CHECK(mode() == "play");
  tick(PAD_START | PAD_SELECT, PAD_START | PAD_SELECT); CHECK(mode() == "pause", "both at once");
}

void timing() {
  launch(load("pad")); play(500);
  auto frames = [&](int ms, int step) { uint32_t from = g->nes->frameClock, n0 = 0; (void)from; int last = g->nes->ram[0x20]; for (int t = 0; t < ms; t += step) { tick(0, 0, step); n0 += (uint8_t)(g->nes->ram[0x20] - last); last = g->nes->ram[0x20]; } return (int)n0; };
  for (int step : {1, 5, 16, 17, 33, 40, 70}) { int n = frames(10000, step); CHECK(abs(n - 601 * (((10000 + step - 1) / step) * step) / 10000) <= 2, "%d ms a call: %d frames in 10 s", step, n); }
  CHECK(nesSpeed().game == 60, "%d", nesSpeed().game); CHECK(nesSpeed().drawn >= 14 && nesSpeed().drawn <= 15, "%d", nesSpeed().drawn);
  int n = frames(600, 200); CHECK(n <= 15 && n >= 12, "a slow board gets at most 5 a call: %d", n);
  n = frames(1, 1); CHECK(n <= 1);
  now += 3600000; int last = g->nes->ram[0x20]; tick(); CHECK((uint8_t)(g->nes->ram[0x20] - last) <= 5);
  now = 0xFFFFFF00; tick(); n = frames(1000, 10); CHECK(n >= 58 && n <= 62, "the clock wraps: %d", n);
}

void memory() {
  nesApi.stop(); CHECK(inUse == 0);
  most = 0; CHECK(launch(load("light"))); size_t rom = most; play(500);
  most = 0; CHECK(launch(load("banks1big"))); play(500); printf("  heap in use: %zu bytes with picture ROM, %zu with picture RAM\n", rom, most);
  CHECK(most <= 110 * 1024);
  nesApi.stop(); nesApi.stop(); CHECK(inUse == 0); CHECK(mode() == "over"); CHECK(!tick());
  for (int k = 0; k < 3; k++) { allowed = k; bool ok = launch(load("banks1big")); allowed = -1; CHECK(!ok && !strcmp(err, "Not enough memory for this game."), "%d %s", k, err); CHECK(inUse == 0); }
  CHECK(!launch({})); CHECK(!strcmp(err, "No game is loaded. Send one from the phone."), "%s", err);
  CHECK(!launch(Bytes(5000))); CHECK(!strcmp(err, "This is not an NES game."));
}

void saves() {
  std::fill(saved.begin(), saved.end(), 7);
  launch(load("pad")); CHECK(g->nes->wram[8191] == 7, "the save comes back"); play(3000); CHECK(!writes, "nothing changed, nothing written");
  nesWrite(*g->nes, 0x6001, 9); play(800); CHECK(!writes); play(400); CHECK(writes == 1 && saved[1] == 9 && saved[0] == 7, "%d", writes);
  nesWrite(*g->nes, 0x7001, 8); nesApi.pause(); CHECK(writes == 2 && saved[4097] == 8);
  tick(PAD_A, PAD_A); nesWrite(*g->nes, 0x6002, 1); nesWrite(*g->nes, 0x7002, 2); nesApi.stop(); CHECK(writes == 4 && saved[2] == 1 && saved[4098] == 2);
  launch(load("light")); nesWrite(*g->nes, 0x6001, 1); play(2000); nesApi.stop(); CHECK(!writes, "a game with no battery never writes");
}

// Games made of noise: they may do anything but crash, hang, or read outside the file
void noise() {
  int stopped = 0;
  for (int k = 0; k < 600; k++) {
    int mapper = k % 5, prg = mapper == 0 || mapper == 3 ? 1 + rnd() % 2 : 1 + rnd() % 6, chr = rnd() % 3;
    Bytes b(16 + prg * 0x4000 + chr * 0x2000);
    for (uint8_t &c : b) c = rnd();
    if (k % 2) for (size_t i = 16; i < b.size(); i++) while ((b[i] & 0x1F) == 0x12 || (b[i] & 0x9F) == 0x02) b[i] = rnd();   // without the bytes that stop the CPU
    uint8_t h[16] = {'N', 'E', 'S', 0x1A, (uint8_t)prg, (uint8_t)chr, (uint8_t)(mapper << 4 | (rnd() & 11))};
    memcpy(b.data(), h, 16);
    if (!launch(b)) { CHECK(false, "%s", err); continue; }
    for (int i = 0; i < 60; i++) { uint16_t p = rnd(); if ((p & BOTH) == BOTH) p &= ~BOTH; tick(p, p & rnd()); }
    for (int i = 0; i < NES_W * NES_H; i++) if (f.px[i] > BOX) { CHECK(false, "colour %d", f.px[i]); break; }
    if (mode() == "over") { if (!stopped++) picture("stopped"); }
  }
  printf("  noise: %d of 600 games stopped the CPU\n", stopped);
  CHECK(stopped > 0 && stopped < 500);
}

// ---------- By hand ----------
double seconds() { timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec / 1e9; }
void speed() {
  for (const char *name : {"light", "heavy", "split", "mmc3"}) for (bool draw : {true, false}) {
    Bytes rom = load(name), px(NES_W * NES_H);
    Nes *n = nesOpen(rom.data());
    double t = seconds();
    for (int i = 0; i < 3000; i++) nesFrame(*n, 0, draw ? px.data() : nullptr);
    printf("%s %s: %.0f us a frame on this Mac\n", name, draw ? "drawn" : "not drawn", (seconds() - t) / 3000 * 1e6);
    nesClose(n);
  }
}
// script: words like "300" (ms with nothing held), "S" or "L200" (buttons A B s=select S=start U D L R, held that long or 80 ms), "=name" (picture), "?" (state)
void playFile(const char *path, char **script, int words) {
  CHECK(launch(loadFile(path)), "%s", err);
  for (int i = 0; i < words; i++) {
    const char *w = script[i];
    if (*w == '=') { picture(w + 1); continue; }
    if (*w == '?') { printf("%u ms: %s, %d game %d drawn, pc %04X\n", now, mode().c_str(), nesSpeed().game, nesSpeed().drawn, g->nes->pc); continue; }
    uint16_t held = 0;
    static const char KEYS[] = "ABsSRLUD";
    for (const char *k; *w && (k = strchr(KEYS, *w)); w++) held |= 1 << (k - KEYS);
    int ms = *w ? atoi(w) : 80;
    if (held) tick(held, held);
    play(ms, held);
  }
}

int main(int argc, char **argv) {
  dir = argv[1];
  if (argc > 2) pics = argv[2];
  std::string what = argc > 3 ? argv[3] : "";
  if (what == "speed") { speed(); return 0; }
  if (what == "play") playFile(argv[4], argv + 5, argc - 5);
  else {
#define RUN(t) printf("%s\n", #t); t()
    RUN(cpuByHand); RUN(cpuAgainstReference); RUN(waitLoops); RUN(mappers); RUN(registers); RUN(headers);
    puts("pictures");
    againstReference("light", 40); againstReference("heavy", 120); againstReference("split", 120); againstReference("sprites", 40);
    againstReference("tall", 40); againstReference("mmc3", 40, 200);
    // mmc3: a scroll changed in the middle of a line shows from the next line on here, at once in the reference
    RUN(undrawn); RUN(input); RUN(timing); RUN(saves); RUN(memory); RUN(noise);
  }
  nesApi.stop(); free(romNow);
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
