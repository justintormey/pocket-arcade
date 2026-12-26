// The tests: ./run.sh. They look inside the game, so they include it whole.
#include "../../doom/src/nes/nes.cpp"
#include "slow6502.h"
#include <random>
#include <string>
#include <vector>

static std::vector<uint8_t> rom;
const uint8_t *host_rom(uint32_t *len) { *len = rom.size(); return rom.empty() ? nullptr : rom.data(); }
static int fails = 0, checks = 0;
static std::vector<uint8_t> kept;                    // the save on the board
static bool flashBroken = false; static int writes = 0;
int host_save_read(uint8_t *to, uint32_t n) { if (kept.empty()) return 0; n = std::min<uint32_t>(n, kept.size()); memcpy(to, kept.data(), n); return n; }
void host_save_write(const uint8_t *from, uint32_t n, uint32_t at) {
  writes++;
  if (flashBroken) return;
  if (kept.size() < at + n) kept.resize(at + n, 0xFF);
  memcpy(&kept[at], from, n);
}
bool host_save_ok() { return !flashBroken; }
#define CHECK(ok, ...) do { checks++; if (!(ok)) { if (fails++ < 20) { printf("FAILED line %d: %s  ", __LINE__, #ok); printf(__VA_ARGS__); puts(""); } } } while (0)
static std::mt19937 rnd(1);
static int R(int n) { return rnd() % n; }
static char err[80];

static void load(const char *name) {
  rom.clear();
  FILE *f = fopen((std::string("roms/") + name + ".nes").c_str(), "rb");
  if (!f) { printf("no %s: run make_roms.py\n", name); exit(1); }
  for (int c; (c = fgetc(f)) != EOF;) rom.push_back(c);
  fclose(f);
}
static void begin(const char *name) { load(name); CHECK(nesApi.start(1, err, sizeof err), "%s: %s", name, err); }
static void make(int mapper, int prg16, int chr8, int flags = 0) {   // random contents
  rom.assign(16 + prg16 * 16384 + chr8 * 8192, 0);
  for (auto &b : rom) b = rnd();
  const uint8_t h[16] = {'N', 'E', 'S', 26, (uint8_t)prg16, (uint8_t)chr8, (uint8_t)(mapper << 4 | flags)};
  memcpy(rom.data(), h, 16);
}
static uint32_t clockMs = 1000;
static bool tick(uint16_t held = 0, uint16_t pressed = 0, uint32_t ms = 17) {
  Frame f;
  return nesApi.frame({held, pressed, false, 0}, clockMs += ms, &f);
}
static std::string stateName() { GameState s; nesApi.state(&s); return s.state; }

// ---------- CPU ----------
static void setBoth(Nes *n, Slow *s) {
  n->a = s->a = rnd(); n->x = s->x = rnd(); n->y = s->y = rnd(); n->sp = s->sp = rnd();
  uint8_t f = rnd();
  s->setFlags(f); n->p = (f & 0xCF) | 0x20;
  n->left = n->steal = 0; n->irq = n->nmi = n->event = 0;
}
static bool same(Nes *n, Slow *s) {
  return n->a == s->a && n->x == s->x && n->y == s->y && n->sp == s->sp && n->p == s->flags(false) && n->pc == s->pc &&
    !memcmp(n->ram, s->mem, 0x800) && !memcmp(n->wram, s->mem + 0x6000, 0x2000);
}

static void cpu() {
  make(0, 2, 1);
  nesApi.start(1, err, sizeof err);
  Nes *n = &g->nes;
  static Slow s;
  int done = 0, crossed = 0;
  for (int op = 0; op < 256; op++) if (Slow::info(op)) {
    int good = 0;
    for (int t = 0; t < 3000; t++) {
      if (t % 100 == 0) {
        for (auto &b : n->ram) b = rnd();
        for (auto &b : n->wram) b = rnd();
        for (size_t i = 16; i < 16 + 32768; i++) rom[i] = rnd();
        memcpy(s.mem, n->ram, 0x800); memcpy(s.mem + 0x6000, n->wram, 0x2000); memcpy(s.mem + 0x8000, &rom[16], 0x8000);
      }
      setBoth(n, &s);
      const int areas[] = {0x0200, 0x6000, 0x8000, 0xA000, 0xC000, 0xE000};
      int area = areas[R(6)], size = area == 0x200 ? 0x600 : 0x2000, at = area + (t % 4 ? R(size) : size - 1 - R(4));    // often at the very end of a bank
      if (at > 0xFFF0) continue;
      uint8_t low = t % 3 ? R(256) : R(8) + 0x60 * R(2);               // often low memory, so writes show
      const uint8_t bytes[3] = {(uint8_t)op, (uint8_t)rnd(), low};
      for (int i = 0; i < 3; i++) {
        int p = at + i;
        if (p >= 0x2000 && p < 0x6000) continue;
        s.mem[Slow::where(p)] = bytes[i];
        if (p < 0x2000) n->ram[p & 0x7FF] = bytes[i]; else if (p < 0x8000) n->wram[p - 0x6000] = bytes[i]; else rom[16 + p - 0x8000] = bytes[i];
      }
      n->pc = s.pc = at;
      int cycles = s.step();
      cpuRun(n, 1);
      if (s.io || (at + 3 > 0x2000 && at < 0x2000)) {               // registers are tested elsewhere; put memory back in step
        memcpy(s.mem, n->ram, 0x800); memcpy(s.mem + 0x6000, n->wram, 0x2000);
        continue;
      }
      good++;
      crossed += cycles != Slow::info(op)[strlen(Slow::info(op)) - 1] - '0';
      CHECK(same(n, &s), "op %02X at %04X: a %02X/%02X p %02X/%02X pc %04X/%04X", op, at, n->a, s.a, n->p, s.flags(false), n->pc, s.pc);
      CHECK(1 - n->left == cycles * 3, "op %02X at %04X: %d dots, not %d", op, at, 1 - n->left, cycles * 3);
      if (fails) return;
    }
    CHECK(good > 300, "op %02X only tried %d times", op, good);
    done++;
  }
  CHECK(done == 151, "%d instructions", done);
  printf("  %d instructions against the slow CPU, %d page crossings or taken branches\n", done, crossed);

  // By hand, so that both CPUs cannot be wrong in the same way.
  struct { std::vector<uint8_t> code; uint8_t a, p, wantA, wantP; int cycles; } hand[] = {
    {{0x69, 0x50}, 0x50, 0x20, 0xA0, 0xE0, 2},        // 80+80: negative and overflow
    {{0x69, 0xFF}, 0x01, 0x20, 0x00, 0x23, 2},        // -1+1: zero and carry
    {{0xE9, 0xB0}, 0x50, 0x21, 0xA0, 0xE0, 2},        // 80-(-80): overflow, borrow
    {{0x69, 0x09}, 0x01, 0x28, 0x0A, 0x28, 2},        // decimal mode does nothing on this chip
    {{0xC9, 0x40}, 0x40, 0x20, 0x40, 0x23, 2},
    {{0x6A}, 0x01, 0x21, 0x80, 0xA1, 2},
    {{0xD0, 0x02}, 0, 0x20, 0, 0x20, 3},
    {{0xD0, 0x02}, 0, 0x22, 0, 0x22, 2},
    {{0xD0, 0x80}, 0, 0x20, 0, 0x20, 4}};             // back over a page
  for (auto &h : hand) {
    n->pc = 0x300; n->a = h.a; n->p = h.p; n->left = 0;
    memcpy(n->ram + 0x300, h.code.data(), h.code.size());
    cpuRun(n, 1);
    CHECK(n->a == h.wantA && n->p == h.wantP && 1 - n->left == h.cycles * 3, "%02X: a %02X p %02X %d dots", h.code[0], n->a, n->p, 1 - n->left);
  }
  n->pc = 0x300; n->ram[0x300] = 0x6C; n->ram[0x301] = 0xFF; n->ram[0x302] = 4; n->ram[0x4FF] = 0x34; n->ram[0x400] = 0x12; n->ram[0x500] = 0x99;
  n->left = 0; cpuRun(n, 1);
  CHECK(n->pc == 0x1234, "JMP (04FF) went to %04X", n->pc);
  // Interrupts: NMI first, what is on the stack, 7 cycles.
  n->pc = 0x300; n->sp = 0xFF; n->p = 0x21; n->nmi = 1; n->irq = IRQ_APU; n->left = 0;
  cpuRun(n, 21);
  CHECK(n->pc == (rom[16 + 0x7FFA] | rom[16 + 0x7FFB] << 8) && n->left == 0, "NMI: %04X left %d", n->pc, n->left);
  CHECK(n->ram[0x1FF] == 3 && n->ram[0x1FE] == 0 && n->ram[0x1FD] == 0x21 && n->p == 0x25, "NMI stack %02X p %02X", n->ram[0x1FD], n->p);
  n->pc = 0x300; n->ram[0x300] = 0xEA; n->p = 0x25; cpuRun(n, 1);
  CHECK(n->pc == 0x301, "interrupt taken though switched off");
  // Some unofficial ones that games use.
  struct { std::vector<uint8_t> code; int cycles; uint8_t a, x, mem; } odd[] = {
    {{0xA7, 0x10}, 3, 0x81, 0x81, 0x81}, {{0x87, 0x10}, 3, 0x0F, 0x3C, 0x0C}, {{0xC7, 0x10}, 5, 0x0F, 0x3C, 0x80}, {{0xE7, 0x10}, 5, 0x8D, 0x3C, 0x82},
    {{0x07, 0x10}, 5, 0x0F, 0x3C, 0x02}, {{0x04, 0x10}, 3, 0x0F, 0x3C, 0x81}, {{0x0C, 0x10, 0x00}, 4, 0x0F, 0x3C, 0x81}, {{0x1A}, 2, 0x0F, 0x3C, 0x81}};
  for (auto &o : odd) {
    n->ram[0x10] = 0x81; n->a = 0x0F; n->x = 0x3C; n->p = 0x21; n->pc = 0x300; n->left = 0; n->irq = 0;
    memcpy(n->ram + 0x300, o.code.data(), o.code.size());
    cpuRun(n, 1);
    CHECK(n->a == o.a && n->x == o.x && n->ram[0x10] == o.mem && 1 - n->left == o.cycles * 3 && n->pc == 0x300 + o.code.size(),
      "%02X: a %02X x %02X mem %02X %d dots pc %04X", o.code[0], n->a, n->x, n->ram[0x10], 1 - n->left, n->pc);
  }
  nesApi.stop();
}

// Skipping through a waiting loop must end exactly where running it one instruction at a time does.
static void idle() {
  make(0, 2, 1);
  nesApi.start(1, err, sizeof err);
  Nes *n = &g->nes;
  const std::vector<std::vector<uint8_t>> loops = {
    {0xA5, 0x10, 0xF0, 0xFC}, {0xAD, 0x10, 0x00, 0xF0, 0xFB}, {0x2C, 0x02, 0x20, 0x10, 0xFB}, {0xAD, 0x02, 0x20, 0x10, 0xFB}, {0x2C, 0x02, 0x20, 0x50, 0xFB},
    {0xA5, 0x10, 0xC5, 0x11, 0xF0, 0xFA}, {0xA5, 0x10, 0x29, 0x01, 0xF0, 0xFA}, {0xAD, 0x02, 0x20, 0x29, 0x40, 0xF0, 0xF9}, {0xA5, 0x10, 0xC9, 0x00, 0xF0, 0xFA},
    {0xA6, 0x10, 0xF0, 0xFC}, {0xA5, 0x10, 0x69, 0x01, 0x90, 0xFA}, {0xA5, 0x10, 0xE6, 0x10, 0x10, 0xFA}, {0x4C, 0x00, 0x03}};
  int skipped = 0;
  for (auto &l : loops) for (int at : {0x300, 0x3FC, 0x3FB}) for (int dots = 1; dots < 700; dots += 1 + R(7)) for (int vblank = 0; vblank < 2; vblank++) {
    if (l[0] == 0x4C && at != 0x300) continue;
    struct { uint8_t a, x, p, status; uint16_t pc; int left, ten; } end[2];
    for (int k = 0; k < 2; k++) {
      memset(n->ram, 0, sizeof n->ram);
      memcpy(n->ram + at, l.data(), l.size());
      memset(n->ram + at + l.size(), 0xEA, 300);
      n->a = 0; n->x = 0; n->p = 0x24; n->pc = at; n->left = 0; n->status = vblank ? 0x80 : 0; n->bus = n->seen = 0;
      if (k) cpuRun(n, dots);
      else { n->left = dots; while (n->left > 0) { int was = n->left; n->left = 0; cpuRun(n, 1); n->left = was - 1 + n->left; } }
      end[k] = {n->a, n->x, n->p, n->status, n->pc, n->left, n->ram[0x10]};
    }
    skipped++;
    CHECK(!memcmp(&end[0], &end[1], sizeof end[0]), "loop %02X at %03X, %d dots: pc %04X/%04X left %d/%d", l[0], at, dots, end[0].pc, end[1].pc, end[0].left, end[1].left);
  }
  printf("  %d waits with and without skipping\n", skipped);
  nesApi.stop();
}

// ---------- Picture: against one worked out pixel by pixel from the definition ----------
static uint8_t full[240][256];                       // places in color memory, 0-31
static bool bgAt(Nes *n, int x, int y, int *color) { // x, y in the whole 512x480 area
  int screen = x / 256 % 2 + y / 240 % 2 * 2, col = x % 256 / 8, row = y % 240 / 8;
  const uint8_t *nt = n->nt[screen], *c = n->chrRam + (n->ctrl & 16 ? 4096 : 0) + nt[row * 32 + col] * 16 + y % 240 % 8;
  int bit = 7 - x % 8, two = (c[0] >> bit & 1) + (c[8] >> bit & 1) * 2;
  int group = nt[960 + row / 4 * 8 + col / 4] >> (row / 2 % 2 * 4 + col / 2 % 2 * 2) & 3;
  *color = two ? group * 4 + two : 0;
  return two;
}
static int spriteAt(Nes *n, int i, int x, int y) {   // 0-3
  const uint8_t *s = n->oam + i * 4;
  int tall = n->ctrl & 32 ? 16 : 8, dx = x - s[3], dy = y - s[0] - 1;
  if (dx < 0 || dx > 7 || dy < 0 || dy >= tall) return 0;
  if (s[2] & 0x40) dx = 7 - dx;
  if (s[2] & 0x80) dy = tall - 1 - dy;
  int tile = tall == 16 ? (s[1] & 1) * 256 + (s[1] & 254) + dy / 8 : (n->ctrl & 8 ? 256 : 0) + s[1];
  const uint8_t *c = n->chrRam + tile * 16 + dy % 8;
  return (c[0] >> (7 - dx) & 1) + (c[8] >> (7 - dx) & 1) * 2;
}
static void slowPicture(Nes *n, int sx, int sy) {
  for (int y = 0; y < 240; y++) {
    std::vector<int> list;
    for (int i = 0; i < 64 && list.size() < 8; i++) if (y - n->oam[i * 4] - 1 >= 0 && y - n->oam[i * 4] - 1 < (n->ctrl & 32 ? 16 : 8)) list.push_back(i);
    for (int x = 0; x < 256; x++) {
      int color = 0;
      bool bg = n->mask & 8 && (x > 7 || n->mask & 2) && bgAt(n, sx + x, sy + y, &color);
      if (n->mask & 16 && (x > 7 || n->mask & 4)) for (int i : list) if (int two = spriteAt(n, i, x, y)) {
        if (!bg || !(n->oam[i * 4 + 2] & 32)) color = 16 + (n->oam[i * 4 + 2] & 3) * 4 + two;
        break;
      }
      full[y][x] = color;
    }
  }
}

static void picture() {
  const char *mirrors[] = {"one above the other", "side by side"};
  int hits = 0, drawn = 0;
  for (int t = 0; t < 400; t++) {
    make(0, 1, 0, t & 1);
    const uint8_t stay[] = {0x4C, 0x00, 0xC0};
    memcpy(&rom[16], stay, 3); rom[16 + 0x3FFC] = 0; rom[16 + 0x3FFD] = 0xC0;
    nesApi.start(1, err, sizeof err);
    Nes *n = &g->nes;
    for (int i = 0; i < 4096; i++) { n->vram[i] = R(4) ? R(6) : rnd(); }
    for (int i = 0; i < 0x2000; i++) n->chrRam[i] = t % 3 == 0 ? rnd() : rnd() & rnd() & rnd();     // empty places and full ones
    for (int i = 0; i < 256; i++) n->oam[i] = rnd();
    if (t % 5 == 0) for (int i = 0; i < 64; i++) n->oam[i * 4] = 40 + R(30);                        // more than 8 on a line
    for (int i = 0; i < 32; i++) { ioWrite(n, 0x2006, 0x3F); ioWrite(n, 0x2006, i); ioWrite(n, 0x2007, i & 3 ? i : 0); }   // each color its own place
    int sx = R(512), sy = R(240) + 240 * R(2);
    ioWrite(n, 0x2000, (rnd() & 0x38) | sx / 256 | sy / 240 * 2);
    ioWrite(n, 0x2005, sx); ioWrite(n, 0x2005, sy % 240);
    ioWrite(n, 0x2001, t % 4 ? 0x1E : R(16) << 1);
    slowPicture(n, sx, sy);
    nesStep(false); nesStep(false); nesStep(true);
    int wrong = 0;
    const uint8_t *px = (uint8_t *)g->px;
    static uint8_t want[NES_H][NES_W];               // the reduction, said another way
    auto across = [&](int y, int x) -> int {
      const uint8_t *s = full[y] + x / 7 * 8;
      return x % 7 < 6 ? s[x % 7] : s[6] != s[5] ? s[6] : s[7];
    };
    for (int y = 0; y < NES_H; y++) for (int x = 0; x < NES_W; x++) {
      int from = 4 + y / 3 * 4 + (y % 3 == 2 ? 3 : y % 3);
      want[y][x] = across(from, x);
      if (y % 3 == 1 && want[y][x] == want[y - 1][x]) want[y][x] = across(from + 1, x);
      wrong += (px[y * NES_W + x] & 0x1F) != want[y][x];
      CHECK((px[y * NES_W + x] & 0xC0) == 0, "palette copy");
    }
    drawn++;
    CHECK(!wrong, "picture %d (%s, mask %02X, ctrl %02X, scroll %d,%d): %d wrong pixels", t, mirrors[t & 1], n->mask, n->ctrl, sx, sy, wrong);
    // Sprite 0 and its neighbors: the first pixel where both are solid.
    n->v = n->t & 0x7FFF;
    for (int y = 0; y < 240; y++) {
      int at = -1, c;
      if ((n->mask & 24) == 24) for (int x = 0; x < 255 && at < 0; x++)
        if ((x > 7 || (n->mask & 6) == 6) && spriteAt(n, 0, x, y) && bgAt(n, sx + x, sy + y, &c)) at = x + 2;
      hits += at >= 0;
      n->status = 0;
      int got = spriteZeroHit(n, y);
      CHECK(got == at, "picture %d line %d: sprite 0 at %d, not %d", t, y, got, at);
      nextLine(n);
    }
  }
  CHECK(hits > 200, "only %d hits", hits);
  printf("  %d pictures against the slow one, %d lines with a sprite 0 hit\n", drawn, hits);
  nesApi.stop();
}

// The same game with every frame drawn and with none drawn must be in the same state at the end.
static uint32_t sum(const void *p, size_t len, uint32_t h) { for (size_t i = 0; i < len; i++) h = (h ^ ((const uint8_t *)p)[i]) * 16777619; return h; }
static uint32_t whole() {
  Nes *n = &g->nes;
  uint32_t h = sum(n->ram, sizeof n->ram + sizeof n->vram + sizeof n->wram, 1);
  h = sum(n->pals, 32 + 256, h);
  const int rest[] = {n->a, n->x, n->y, n->sp, n->p, n->pc, n->left, n->v, n->t, n->status, n->irq, n->apuLeft};
  return sum(rest, sizeof rest, h);
}
static void skipping() {
  for (const char *name : {"light", "heavy", "scroll-v", "scroll-h", "mapper1", "mapper4"}) {
    uint32_t h[2];
    for (int k = 0; k < 2; k++) {
      begin(name);
      for (int i = 0; i < 200; i++) nesStep(k);
      h[k] = whole();
      nesApi.stop();
    }
    CHECK(h[0] == h[1], "%s: a skipped frame changes the game", name);
  }
}

// ---------- Timing of what games see ----------
static void timing() {
  begin("light");
  Nes *n = &g->nes;
  for (int i = 0; i < 20; i++) nesStep(false);
  uint8_t was = n->ram[0x10];
  for (int i = 0; i < 100; i++) nesStep(false);
  CHECK((uint8_t)(n->ram[0x10] - was) == 100, "%d NMIs in 100 frames", (uint8_t)(n->ram[0x10] - was));
  // $2002: vblank shows once, then is gone.
  n->status = 0x80; n->second = 1;
  CHECK((ioRead(n, 0x2002) & 0x80) && !(ioRead(n, 0x2002) & 0x80) && !n->second, "reading 2002");
  // Switching NMI on while vblank is set fires at once.
  n->ctrl = 0; n->status = 0x80; n->nmi = 0; ioWrite(n, 0x2000, 0x80);
  CHECK(n->nmi, "late NMI");
  // Sound: a note's counter runs out, the frame interrupt comes about every frame unless it is switched off.
  n->irq = 0;
  ioWrite(n, 0x4015, 1); ioWrite(n, 0x4000, 0); ioWrite(n, 0x4003, 3 << 3);        // length 2
  CHECK(ioRead(n, 0x4015) & 1, "note on");
  nesStep(false); nesStep(false);
  CHECK(!(ioRead(n, 0x4015) & 1), "note should be over");
  ioWrite(n, 0x4000, 0x20); ioWrite(n, 0x4003, 3 << 3); nesStep(false); nesStep(false);
  CHECK(ioRead(n, 0x4015) & 1, "a held note stays on");
  ioWrite(n, 0x4015, 0);
  CHECK(!(ioRead(n, 0x4015) & 15), "switched off");
  ioWrite(n, 0x4017, 0x40); for (int i = 0; i < 5; i++) nesStep(false);
  CHECK(!(ioRead(n, 0x4015) & 0x40), "frame interrupt though switched off");
  ioWrite(n, 0x4017, 0); nesStep(false); nesStep(false);
  CHECK(ioRead(n, 0x4015) & 0x40, "no frame interrupt");
  CHECK(!(ioRead(n, 0x4015) & 0x40), "reading clears it");
  // A drum sample's end interrupt.
  ioWrite(n, 0x4017, 0x40); ioWrite(n, 0x4010, 0x8F); ioWrite(n, 0x4013, 1); ioWrite(n, 0x4015, 16);
  CHECK(ioRead(n, 0x4015) & 16, "sample playing");
  nesStep(false); nesStep(false);
  CHECK((ioRead(n, 0x4015) & 0x90) == 0x80, "sample end: %02X", ioRead(n, 0x4015));
  nesApi.stop();
}

// ---------- Cartridges ----------
static void mappers() {
  struct { const char *name; int right, a, b; } want[] = {{"mapper1", 15, 20, 8}, {"mapper2", 7, 0, 0}, {"mapper3", 1, 16, 28}, {"mapper4", 15, 9, 12}};
  for (auto &w : want) {
    begin(w.name);
    for (int i = 0; i < 60; i++) nesStep(false);
    const uint8_t *r = g->nes.ram;
    CHECK(r[0x30] == w.right && r[0x31] == 0, "%s: %d banks right, %d wrong", w.name, r[0x30], r[0x31]);
    if (w.a) CHECK(r[0x33] == w.a && r[0x34] == w.b, "%s: picture banks %d %d", w.name, r[0x33], r[0x34]);
    nesApi.stop();
  }
  auto screens = [&](int a, int b, int c, int d) { Nes *n = &g->nes; const int w[] = {a, b, c, d}; for (int i = 0; i < 4; i++) if (n->nt[i] != n->vram + w[i] * 1024) return false; return true; };
  make(1, 3, 1); nesApi.start(1, err, 80);             // the last bank is fixed at the top, also with an odd number of them
  CHECK(!memcmp((const uint8_t *)(g->nes.bank[6] + 0xC000), &rom[16 + 2 * 16384], 8192), "mapper 1: not the last bank");
  make(0, 1, 1, 1); nesApi.start(1, err, 80); CHECK(screens(0, 1, 0, 1), "side by side");
  make(0, 1, 1, 0); nesApi.start(1, err, 80); CHECK(screens(0, 0, 1, 1), "one above the other");
  make(4, 2, 1, 8); nesApi.start(1, err, 80); CHECK(screens(0, 1, 2, 3), "four screens");
  make(4, 2, 1, 0); nesApi.start(1, err, 80);
  Nes *n = &g->nes;
  ioWrite(n, 0xA000, 0); CHECK(screens(0, 1, 0, 1), "mapper 4 side by side");
  ioWrite(n, 0xA000, 1); CHECK(screens(0, 0, 1, 1), "mapper 4 one above the other");
  ioWrite(n, 0xC000, 10); ioWrite(n, 0xC001, 0); ioWrite(n, 0xE001, 0);
  int lines = 0;
  while (!n->irq && lines < 100) { mapperLine(n); lines++; }
  CHECK(lines == 11, "line interrupt after %d", lines);
  ioWrite(n, 0xE000, 0); CHECK(!n->irq && !n->irqOn, "acknowledge");
  ioWrite(n, 0x8000, 0x46); ioWrite(n, 0x8001, 1);
  CHECK(n->bank[6] + 0xC000 == (uintptr_t)n->prgRom + 0x2000 && n->bank[4] + 0x8000 == (uintptr_t)n->prgRom + 2 * 0x2000, "mapper 4, swapped");
  make(1, 8, 2); nesApi.start(1, err, 80); n = &g->nes;
  auto serial = [&](int at, int v) { for (int i = 0; i < 5; i++) ioWrite(n, at, v >> i); };
  serial(0x8000, 0x02); CHECK(screens(0, 1, 0, 1), "mapper 1 mirror 2");
  serial(0x8000, 0x00); CHECK(screens(0, 0, 0, 0), "mapper 1 mirror 0");
  serial(0xE000, 5); CHECK(n->bank[4] + 0x8000 == (uintptr_t)n->prgRom + 4 * 0x4000, "mapper 1, 32 KB");
  serial(0x8000, 0x08); CHECK(n->bank[6] + 0xC000 == (uintptr_t)n->prgRom + 5 * 0x4000 && n->bank[4] + 0x8000 == (uintptr_t)n->prgRom, "mapper 1, first bank fixed");
  begin("heavy");
  for (int i = 0; i < 60; i++) nesStep(false);
  int was = g->nes.ram[0x36]; nesStep(false);
  CHECK((uint8_t)(g->nes.ram[0x36] - was) == 14, "heavy: %d line interrupts a frame", (uint8_t)(g->nes.ram[0x36] - was));
  nesApi.stop();
}

// ---------- Buttons, pause, clock ----------
static void buttons() {
  begin("light");
  for (int i = 0; i < 20; i++) tick();
  const uint8_t *seen = &g->nes.ram[0x20];           // A B SELECT START UP DOWN LEFT RIGHT, A highest
  const struct { int held, want; } one[] = {{PAD_A, 0x80}, {PAD_B, 0x40}, {PAD_SELECT, 0x20}, {PAD_START, 0x10}, {PAD_UP, 8}, {PAD_DOWN, 4}, {PAD_LEFT, 2}, {PAD_RIGHT, 1},
    {PAD_LEFT | PAD_RIGHT, 0}, {PAD_UP | PAD_DOWN | PAD_A, 0x80}, {PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT, 0}, {PAD_UP | PAD_LEFT, 10}};
  for (auto &o : one) {
    for (int i = 0; i < 4; i++) tick(o.held, i ? 0 : o.held);
    CHECK(*seen == o.want, "held %02X, game sees %02X", o.held, *seen);
    for (int i = 0; i < 5; i++) tick();
    CHECK(*seen == 0, "let go of %02X, game sees %02X", o.held, *seen);
  }
  tick(0, PAD_A);                                    // down and up again between two frames
  bool got = *seen == 0x80;
  for (int i = 0; i < 3; i++) { tick(); got |= *seen == 0x80; }
  CHECK(got, "quick tap lost");
  for (int i = 0; i < 5; i++) tick();
  // Pause with both buttons, in either order; nothing moves; the press that ends it stays out of the game.
  for (int k = 0; k < 2; k++) {
    int first = k ? PAD_START : PAD_SELECT, second = k ? PAD_SELECT : PAD_START;
    tick(first, first); tick(first | second, second);
    CHECK(stateName() == "pause", "not paused");
    uint8_t frames = g->nes.ram[0x10];
    for (int i = 0; i < 20; i++) tick(i < 5 ? first | second : 0);
    CHECK(g->nes.ram[0x10] == frames && stateName() == "pause", "the game ran on");
    tick(PAD_START, PAD_START);
    CHECK(stateName() == "play", "still paused");
    bool leak = false;
    for (int i = 0; i < 10; i++) { tick(PAD_START); leak |= *seen != 0; }
    CHECK(!leak && g->nes.ram[0x10] != frames, "the press that ended the pause reached the game");
    for (int i = 0; i < 5; i++) tick();
    tick(PAD_START, PAD_START); tick(PAD_START); tick(PAD_START);
    CHECK(*seen == 0x10, "START dead after a pause");
    for (int i = 0; i < 5; i++) tick();
  }
  nesApi.pause(); CHECK(stateName() == "pause", "pause()"); nesApi.pause(); CHECK(stateName() == "pause", "pause() twice");
  tick(0, 0, 100000); tick(PAD_A, PAD_A);
  uint8_t f = g->nes.ram[0x10]; tick();
  CHECK((uint8_t)(g->nes.ram[0x10] - f) <= 2, "time in the pause was made up for");
  nesApi.stop();

  for (int step : {1, 5, 16, 20, 33, 50, 80}) {      // the board calls at any pace; the game keeps its own
    begin("light");
    tick(0, 0, 1);
    int most = 0, count = 0, ahead = 0;
    uint8_t last = g->nes.ram[0x10];
    for (int ms = step; ms <= 20000; ms += step) {
      tick(0, 0, step);
      int now = (uint8_t)(g->nes.ram[0x10] - last);
      last += now; count += now;
      if (now > most) most = now;
      if (count > ms * 0.0600988 + 2) ahead++;       // 2: what was left over from before
    }
    CHECK(!ahead, "%d ms a call: ahead of the clock %d times", step, ahead);
    CHECK(count >= 1202 - 6, "%d ms a call: %d frames in 20 seconds, 1202 wanted", step, count);
    CHECK(most <= MAX_BEHIND, "%d in one go", most);
    CHECK(abs(nesSpeed().game - 60) <= 3, "%d ms a call: says %d frames a second", step, nesSpeed().game);
    CHECK(step < 17 || nesSpeed().drawn >= 1000 / step - 1, "%d ms a call: %d drawn", step, nesSpeed().drawn);
    nesApi.stop();
  }
  begin("light");
  tick(0, 0, 1);
  uint8_t start = g->nes.ram[0x10]; int count = 0;
  for (int i = 0; i < 60000; i++) { tick(0, 0, 1); count += (uint8_t)(g->nes.ram[0x10] - start); start = g->nes.ram[0x10]; }
  CHECK(count >= 3600 && count <= 3612, "%d frames in a minute, 3606 wanted", count);
  g->count = {0, 0};
  // One that has crashed says so, and pausing or buttons do nothing.
  g->nes.pc = 0x300; g->nes.ram[0x300] = 0x02; g->nes.ctrl = 0; g->nes.irq = 0; g->nes.nmi = 0;
  tick(); tick();
  CHECK(stateName() == "over", "crashed game: %s", stateName().c_str());
  tick(BOTH, BOTH); CHECK(stateName() == "over", "crashed game");
  nesApi.stop();
}

// ---------- Saved games ----------
static void saves() {
  auto put = [](uint32_t at, uint8_t v) { ioWrite(&g->nes, at, v); };
  auto run = [](int ms) { for (int t = 0; t < ms; t += 17) tick(); };
  auto fresh = [](int flags) { load("light"); rom[6] |= flags; kept.clear(); writes = 0; flashBroken = false; CHECK(nesApi.start(1, err, sizeof err), "%s", err); tick(); };
  fresh(0); put(0x6000, 7); run(3000); nesApi.pause(); nesApi.stop(); CHECK(!writes, "a game with no battery was saved");
  fresh(2); run(3000); CHECK(!writes, "saved with nothing to save");
  put(0x6005, 7); put(0x7FFF, 9); run(500); CHECK(!writes, "saved while the game may still be writing");
  run(1200); CHECK(writes == 2 && kept.size() == 8192 && kept[5] == 7 && kept[8191] == 9, "%d writes", writes);
  put(0x6005, 7); run(2000); CHECK(writes == 2, "the same value was saved again");
  put(0x7000, 3); run(2000); CHECK(writes == 3 && kept[0x1000] == 3, "only the changed half: %d", writes);
  for (int t = 0; t < 21500; t += 17) { put(0x6010, t / 17); tick(); }
  CHECK(writes >= 4 && writes <= 5, "a game that never stops writing: %d", writes);
  put(0x6020, 0x55); nesApi.pause(); CHECK(kept[0x20] == 0x55, "pause must save");
  put(0x6021, 0x66); nesApi.stop(); CHECK(kept[0x21] == 0x66, "leaving must save");
  CHECK(nesApi.start(1, err, sizeof err) && g->nes.wram[5] == 7 && g->nes.wram[0x1FFF] == 9 && g->nes.wram[0x21] == 0x66, "the save did not come back");
  tick(); flashBroken = true; put(0x6030, 1); run(5000); CHECK(writes < 14, "a broken save is tried too often: %d", writes);
  CHECK(kept[0x30] != 1, "test"); flashBroken = false; run(2500); CHECK(kept[0x30] == 1, "not tried again");
  flashBroken = true; put(0x6031, 1); nesApi.pause(); nesApi.stop();              // must not hang
  flashBroken = false; kept.clear();
}

// ---------- Files that are no good, and memory ----------
static void headers() {
  char title[17];
  auto bad = [&](const char *why) {
    err[0] = 0;
    CHECK(!nesHeaderOk(rom.data(), rom.size(), title, err, sizeof err), "%s was taken", why);
    CHECK(strlen(err) > 10, "%s: no words", why);
    CHECK(!nesApi.start(1, err, sizeof err) && !g, "%s started", why);
    printf("  %-14s %s\n", why, err);
  };
  make(0, 1, 1); CHECK(nesHeaderOk(rom.data(), rom.size(), title, err, sizeof err) && title[0] && strlen(title) < 17, "good one");
  rom.push_back(0); CHECK(nesHeaderOk(rom.data(), rom.size(), title, err, sizeof err), "a byte more is fine");
  make(0, 1, 1); rom.resize(rom.size() - 1); bad("cut short");
  make(0, 1, 1); rom.resize(10); bad("tiny");
  make(0, 1, 1); rom[0] = 'X'; bad("not NES");
  make(5, 1, 1); bad("mapper 5");
  make(0, 1, 1); rom[7] = 0x40; bad("mapper 64");
  make(0, 1, 1, 4); bad("trainer");
  make(0, 1, 1); rom[4] = 0; bad("no program");
  make(0, 1, 1); rom[7] = 1; bad("arcade");
  make(0, 1, 1); rom[7] = 9; rom[13] = 2; rom[15] = 4; bad("arcade");
  make(1, 2, 0); rom[8] = 4; bad("saves too much");
  make(1, 2, 0); rom[7] |= 8; rom[10] = 0x77; bad("saves too much");
  make(1, 2, 0); rom[7] |= 8; rom[10] = 0x90; bad("saves too much");
  make(4, 64, 32); bad("too big");
  rom.clear(); CHECK(!nesApi.start(1, err, sizeof err), "none"); printf("  %-14s %s\n", "none", err);
  CHECK(!nesHeaderOk(nullptr, 0, title, err, sizeof err), "null");
  make(5, 1, 1); CHECK(!nesHeaderOk(rom.data(), rom.size(), title, nullptr, 0), "no place for the words"); rom.clear();
  CHECK(sizeof(Game) + 8192 <= 110 * 1024, "too much memory");
  printf("  memory: %zu bytes, and 8192 more for games that draw their own tiles\n", sizeof(Game));
  Frame f; GameState s;
  CHECK(!nesApi.frame({0, 0, false, 0}, 1, &f), "frame with no game"); nesApi.state(&s); nesApi.pause(); nesApi.stop();
}

// ---------- Nonsense: must neither crash nor hang (the sanitizers watch) ----------
static void nonsense() {
  int stopped = 0, runs = 0;
  for (int t = 0; t < 1500; t++) {
    if (t % 3 == 0) {
      const char *names[] = {"light", "heavy", "scroll-v", "mapper1", "mapper2", "mapper3", "mapper4"};
      load(names[t / 3 % 7]);
      for (int i = 0; i < 1 + R(60); i++) rom[16 + R(rom.size() - 16)] = rnd();
    } else {
      make(t % 5, 1 << R(4), R(3), R(16) & 11);
      if (t % 3 == 1) for (size_t i = 16; i < rom.size(); i++) if (R(4) == 0) { const uint8_t like[] = {0x20, 0x40, 0x8D, 0x9D, 0x80, 0xAD, 0x2C, 0x06, 0x07, 0x00, 0x14}; rom[i] = like[R(11)]; }
    }
    if (!nesApi.start(1, err, sizeof err)) { CHECK(0, "%s", err); continue; }
    if (t & 1) { ioWrite(&g->nes, 0x2001, 0x1E); g->nes.p &= ~4; }
    for (int i = 0; i < 40; i++) tick(rnd() & 255, R(8) ? 0 : rnd() & 255, R(60));
    stopped += stateName() == "over";
    runs++;
  }
  nesApi.stop();
  CHECK(stopped > 20 && stopped < runs - 200, "%d of %d stopped", stopped, runs);
  printf("  %d broken games, %d of them stopped with words\n", runs, stopped);
}

int main() {
  const struct { const char *name; void (*run)(); } all[] = {{"cpu", cpu}, {"waiting loops", idle}, {"picture", picture}, {"skipped frames", skipping}, {"timing", timing},
    {"mappers", mappers}, {"buttons, pause, clock", buttons}, {"saved games", saves}, {"bad files, memory", headers}, {"nonsense", nonsense}};
  for (auto &t : all) { int was = fails; printf("%s\n", t.name); t.run(); if (fails == was) puts("  ok"); }
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
